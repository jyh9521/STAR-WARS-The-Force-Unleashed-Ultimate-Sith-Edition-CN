// Offline test host: opens packs through the plugin the way the game does and
// writes the virtual file to disk, so it can be compared with the original.
#include <windows.h>
#include <cstdio>
#include <vector>
#pragma comment(linker, "/include:_X3DAudioRef")
extern "C" __declspec(dllimport) void X3DAudioInitialize();
extern "C" { void* X3DAudioRef = (void*)&X3DAudioInitialize; }
static volatile bool g_done; static DWORD g_got;
static void CALLBACK Done(DWORD e, DWORD n, LPOVERLAPPED) { g_got = e ? 0 : n; g_done = true; }
// Puts the import table back to the kernel32 addresses, as another patch or a copy protection might do.
static void ResetImports() {
    BYTE* b = (BYTE*)GetModuleHandleA(0);
    auto nt = (IMAGE_NT_HEADERS*)(b + ((IMAGE_DOS_HEADER*)b)->e_lfanew);
    for (auto d = (IMAGE_IMPORT_DESCRIPTOR*)(b + nt->OptionalHeader.DataDirectory[1].VirtualAddress); d->Name; ++d) {
        if (_stricmp((char*)b + d->Name, "KERNEL32.dll")) continue;
        auto nm = (IMAGE_THUNK_DATA*)(b + d->OriginalFirstThunk), fn = (IMAGE_THUNK_DATA*)(b + d->FirstThunk);
        for (; nm->u1.AddressOfData; ++nm, ++fn) {
            DWORD old; VirtualProtect(fn, 4, PAGE_READWRITE, &old);
            fn->u1.Function = (DWORD)GetProcAddress(GetModuleHandleA("kernel32"), (char*)((IMAGE_IMPORT_BY_NAME*)(b + nm->u1.AddressOfData))->Name);
            VirtualProtect(fn, 4, old, &old);
        }
    }
}
int main(int c, char** v) { // host <pack> <out> <mode: sync|ov|ex>, or host open <packs...>
    if (getenv("RESET_IMPORTS")) ResetImports();
    if (c > 2 && !strcmp(v[1], "open")) { // only builds the views; results are in the log
        for (int i = 2; i < c; ++i) {
            HANDLE h = CreateFileA(v[i], GENERIC_READ, 0, 0, OPEN_EXISTING, 0, 0);
            if (h == INVALID_HANDLE_VALUE) return 3;
            CloseHandle(h);
        }
        return 0;
    }
    if (c < 4) return 2;
    bool ov = strcmp(v[3], "sync") != 0, ex = !strcmp(v[3], "ex");
    ULONGLONG t0 = GetTickCount64();
    HANDLE h = CreateFileA(v[1], GENERIC_READ, 0, 0, OPEN_EXISTING, ov ? FILE_FLAG_OVERLAPPED : 0, 0);
    if (h == INVALID_HANDLE_VALUE) return 3;
    ULONGLONG t1 = GetTickCount64();
    DWORD size = GetFileSize(h, 0), at = 0;
    FILE* f = fopen(v[2], "wb"); std::vector<char> b(1000003);
    while (at < size) {
        DWORD got = 0; OVERLAPPED o = {}; o.Offset = at;
        if (ex) { g_done = false; if (!ReadFileEx(h, b.data(), (DWORD)b.size(), &o, Done)) return 4; while (!g_done) SleepEx(1000, TRUE); got = g_got; }
        else if (ov) { o.hEvent = CreateEventA(0, 1, 0, 0); if (!ReadFile(h, b.data(), (DWORD)b.size(), 0, &o) && GetLastError() != ERROR_IO_PENDING) return 5; if (!GetOverlappedResult(h, &o, &got, TRUE)) return 6; CloseHandle(o.hEvent); }
        else if (!ReadFile(h, b.data(), (DWORD)b.size(), &got, 0)) return 7;
        if (!got) return 8;
        fwrite(b.data(), 1, got, f); at += got;
    }
    fclose(f); CloseHandle(h);
    printf("open %llu ms, read %lu bytes\n", t1 - t0, at);
    return 0;
}
