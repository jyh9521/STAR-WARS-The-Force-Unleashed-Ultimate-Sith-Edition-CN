// Offline test host: opens packs through the plugin the way the game does and
// writes the virtual file to disk, so it can be compared with the original.
#include <windows.h>
#include <cstdio>
#include <string>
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
// Reads packs with the game's own file class (LECInFile: fopen, fseek and fread of its C runtime): first the
// tables in the order of the game's loader, then blocks from the end to the start against overlapped reads.
static int GameReads(int c, char** v) { // host game <game folder> <packs, relative to it...>
    typedef void(__fastcall* Ctor)(void*, int); typedef bool(__fastcall* OpenFn)(void*, int, const char*);
    typedef unsigned(__fastcall* ReadFn)(void*, int, void*, unsigned); typedef bool(__fastcall* SeekFn)(void*, int, unsigned);
    if (!SetCurrentDirectoryA(v[2])) return 10;
    HMODULE m = LoadLibraryExA((std::string(v[2]) + "\\ScumLibLEC_Retail.dll").c_str(), 0, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!m) { printf("library not loaded: %lu\n", GetLastError()); return 11; }
    auto ctor = (Ctor)GetProcAddress(m, "??0LECInFile@@QAE@XZ"), close = (Ctor)GetProcAddress(m, "?Close@LECInFile@@QAEXXZ");
    auto open = (OpenFn)GetProcAddress(m, "?Open@LECInFile@@QAE_NPBD@Z");
    auto read = (ReadFn)GetProcAddress(m, "?Read@LECInFile@@QAEIPAXI@Z");
    auto seek = (SeekFn)GetProcAddress(m, "?Seek@LECInFile@@QAE_NI@Z");
    if (!ctor || !close || !open || !read || !seek) return 12;
    int bad = 0;
    for (int i = 3; i < c; ++i) {
        DWORD o[16] = {}, hd[20] = {}; const char* why = 0;
        ctor(o, 0);
        if (!open(o, 0, v[i])) { printf("%s: not opened\n", v[i]); ++bad; continue; }
        read(o, 0, hd, 80);
        std::vector<char> names(hd[6] + hd[7]), idx(hd[11] * 16 + 16);
        std::vector<DWORD> tab(hd[2] * 16);
        if (hd[6]) read(o, 0, names.data(), hd[6]);
        read(o, 0, names.data(), hd[7]);
        read(o, 0, tab.data(), hd[2] * 64);
        seek(o, 0, hd[8]); read(o, 0, idx.data(), hd[11] * 16);
        DWORD* x = (DWORD*)idx.data();
        for (DWORD k = 0; k < hd[11] && !why; ++k)
            if (x[k * 4] >= hd[2]) why = "bad index entry";
            else if (k && x[k * 4 + 1] != ((x[k * 4 - 3] + tab[x[k * 4 - 4] * 16 + 10] + 15) & ~15u)) why = "bad offset";
        HANDLE h = CreateFileA(v[i], GENERIC_READ, FILE_SHARE_READ, 0, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, 0);
        DWORD size = GetFileSize(h, 0); const DWORD step = 3000017;
        std::vector<char> a(step), b(step);
        for (DWORD at = size / step * step; !why; at -= step) {
            DWORD n = size - at < step ? size - at : step, got = 0; OVERLAPPED ov = {}; ov.Offset = at; ov.hEvent = CreateEventA(0, 1, 0, 0);
            if (n && ((!ReadFile(h, a.data(), n, 0, &ov) && GetLastError() != ERROR_IO_PENDING) || !GetOverlappedResult(h, &ov, &got, TRUE) || got != n)) why = "overlapped read";
            CloseHandle(ov.hEvent);
            seek(o, 0, at);
            if (!why && (read(o, 0, b.data(), n) != n || memcmp(a.data(), b.data(), n))) why = "contents differ";
            if (!at) break;
        }
        CloseHandle(h); close(o, 0);
        if (why) { printf("%s: %s\n", v[i], why); ++bad; }
    }
    printf("%d packs read through the game's file class, %d failed\n", c - 3, bad);
    return bad ? 13 : 0;
}
int main(int c, char** v) { // host <pack> <out> <mode: sync|ov|ex>, or host open <packs...>
    if (getenv("RESET_IMPORTS")) ResetImports();
    if (c > 3 && !strcmp(v[1], "game")) return GameReads(c, v);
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
