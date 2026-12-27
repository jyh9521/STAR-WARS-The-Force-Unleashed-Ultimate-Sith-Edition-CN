// Runtime localization layer for Star Wars: The Force Unleashed (PC, 32-bit).
//
// The DLL is loaded by the game's own import of X3DAudio1_6.dll, so it does not
// depend on any dinput8.dll loader. It presents a virtual view of each
// LevelPacks\*_pc.lp file: string tables, font metrics and font atlases are
// replaced on the fly, everything else is read from the original file.
// No game file is modified. Any failure falls back to the original data.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <cstdint>
#include <cstdio>
#include <cstdarg>
#include <cmath>
#include <cstring>
#include <algorithm>
#include <map>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

typedef std::vector<uint8_t> Bytes;

// ---------------------------------------------------------------- utilities
static char g_dir[MAX_PATH];
static SRWLOCK g_logLock = SRWLOCK_INIT;

static void Log(const char* fmt, ...) {
    AcquireSRWLockExclusive(&g_logLock);
    static bool first = true;
    std::string p = std::string(g_dir) + "SWTFU_CN\\SWTFU_CN.log";
    if (FILE* f = fopen(p.c_str(), first ? "w" : "a")) {
        first = false;
        va_list a; va_start(a, fmt); vfprintf(f, fmt, a); va_end(a);
        fputc('\n', f); fclose(f);
    }
    ReleaseSRWLockExclusive(&g_logLock);
}

static uint32_t U32(const uint8_t* p) { uint32_t v; memcpy(&v, p, 4); return v; }
static uint16_t U16(const uint8_t* p) { uint16_t v; memcpy(&v, p, 2); return v; }
static float    F32(const uint8_t* p) { float v; memcpy(&v, p, 4); return v; }
static void Put32(uint8_t* p, uint32_t v) { memcpy(p, &v, 4); }
static void Put16(uint8_t* p, uint16_t v) { memcpy(p, &v, 2); }
static void PutF(uint8_t* p, float v) { memcpy(p, &v, 4); }

static uint64_t Hash(const void* d, size_t n, uint64_t h = 1469598103934665603ull) {
    const uint8_t* p = (const uint8_t*)d;
    for (size_t i = 0; i < n; ++i) { h ^= p[i]; h *= 1099511628211ull; }
    return h;
}

struct Fail { const char* why; };
static void Need(bool ok, const char* why) { if (!ok) throw Fail{ why }; }

typedef HANDLE (WINAPI* CreateFileA_t)(LPCSTR, DWORD, DWORD, LPSECURITY_ATTRIBUTES, DWORD, DWORD, HANDLE);
typedef BOOL (WINAPI* ReadFile_t)(HANDLE, LPVOID, DWORD, LPDWORD, LPOVERLAPPED);
typedef BOOL (WINAPI* ReadFileEx_t)(HANDLE, LPVOID, DWORD, LPOVERLAPPED, LPOVERLAPPED_COMPLETION_ROUTINE);
typedef BOOL (WINAPI* CloseHandle_t)(HANDLE);
static CreateFileA_t  o_CreateFileA;
static ReadFile_t     o_ReadFile;
static ReadFileEx_t   o_ReadFileEx;
static CloseHandle_t  o_CloseHandle;
typedef int32_t (__stdcall* BinkDoFrame_t)(uint32_t* bink);
static BinkDoFrame_t  o_BinkDoFrame;

struct File {
    HANDLE h = INVALID_HANDLE_VALUE;
    uint32_t size = 0;
    SRWLOCK lock = SRWLOCK_INIT;
    ~File() { if (h != INVALID_HANDLE_VALUE) o_CloseHandle(h); }
    bool Open(const char* p) {
        h = o_CreateFileA(p, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                          OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h == INVALID_HANDLE_VALUE) return false;
        size = ::GetFileSize(h, nullptr);
        return size != INVALID_FILE_SIZE;
    }
    bool Read(uint32_t off, void* dst, uint32_t n) {
        AcquireSRWLockExclusive(&lock);
        DWORD got = 0;
        bool ok = ::SetFilePointer(h, (LONG)off, nullptr, FILE_BEGIN) != INVALID_SET_FILE_POINTER &&
                  o_ReadFile(h, dst, n, &got, nullptr) && got == n;
        ReleaseSRWLockExclusive(&lock);
        return ok;
    }
    Bytes Get(uint32_t off, uint32_t n) {
        Need(off <= size && n <= size - off, "read outside file");
        Bytes b(n);
        Need(!n || Read(off, b.data(), n), "file read failed");
        return b;
    }
};

// ----------------------------------------------------------- localized data
struct Glyph { uint16_t code, x, y, w, h; };
struct Font {
    uint32_t scale, tw, th, sw, sh, off, size; // sw, sh: original atlas; the rest in texels, scale per pixel
    std::vector<Glyph> glyphs;
};
struct Data {
    File file;
    uint64_t id = 0;
    std::map<std::string, std::unordered_map<std::string, std::wstring>> tables;
    std::vector<Font> fonts;
    std::map<std::string, size_t> metrics, atlases;
    std::map<std::string, Bytes> files; // replaced as a whole
};

// Chinese text for the opening movie, which has its English text in the picture.
struct Mask { uint32_t x, y, w, h, from, to; Bytes px; };
struct Movie { uint32_t w = 0, h = 0, frames = 0; Mask card, crawl; std::vector<Mask> subs; };

static std::string Lower(std::string s) {
    for (char& c : s) if (c >= 'A' && c <= 'Z') c += 32;
    return s;
}

static std::unique_ptr<Data> LoadData() {
    std::unique_ptr<Data> d(new Data);
    std::string p = std::string(g_dir) + "SWTFU_CN\\SWTFU_CN.dat";
    Need(d->file.Open(p.c_str()), "SWTFU_CN.dat not found");
    Bytes h = d->file.Get(0, 16);
    Need(!memcmp(h.data(), "SFCN", 4) && U32(&h[4]) == 3, "SWTFU_CN.dat has an unsupported format");
    uint32_t metaSize = U32(&h[8]);
    Bytes m = d->file.Get(16, metaSize);
    d->id = Hash(m.data(), m.size(), Hash(h.data(), h.size()));
    size_t o = 0;
    auto need = [&](size_t n) { Need(n <= m.size() - o, "SWTFU_CN.dat is truncated"); };
    auto u32 = [&]() { need(4); uint32_t v = U32(&m[o]); o += 4; return v; };
    auto u16 = [&]() { need(2); uint16_t v = U16(&m[o]); o += 2; return v; };
    auto str = [&]() { size_t n = u16(); need(n); std::string s((char*)m.data() + o, n); o += n; return s; };
    for (uint32_t n = u32(); n--;) {
        auto& t = d->tables[Lower(str())];
        for (uint32_t k = u32(); k--;) {
            std::string id = str();
            size_t len = u16(); need(len * 2);
            std::wstring w(len, 0);
            if (len) memcpy(&w[0], &m[o], len * 2);
            o += len * 2;
            t[id] = w;
        }
    }
    for (uint32_t n = u32(); n--;) {
        Font f;
        std::string metric = Lower(str());
        size_t idx = d->fonts.size();
        d->metrics[metric] = idx;
        for (uint32_t k = u32(); k--;) d->atlases[Lower(str())] = idx;
        f.scale = u32(); f.tw = u32(); f.th = u32(); f.sw = u32(); f.sh = u32();
        f.off = u32(); f.size = u32();
        Need(f.scale >= 1 && f.scale <= 4 && f.size == f.tw * f.th && f.sw * f.scale <= f.tw && f.sh * f.scale <= f.th, "bad font record");
        for (uint32_t k = u32(); k--;) {
            Glyph g; g.code = u16(); g.x = u16(); g.y = u16(); g.w = u16(); g.h = u16();
            f.glyphs.push_back(g);
        }
        d->fonts.push_back(f);
    }
    for (uint32_t n = u32(); n--;) {
        std::string name = Lower(str());
        uint32_t len = u32(); need(len);
        d->files[name] = Bytes(m.begin() + o, m.begin() + o + len);
        o += len;
    }
    return d;
}

static std::unique_ptr<Movie> LoadMovie() {
    std::unique_ptr<Movie> v(new Movie);
    File f;
    std::string p = std::string(g_dir) + "SWTFU_CN\\SWTFU_CN.dat";
    Need(f.Open(p.c_str()), "SWTFU_CN.dat not found");
    Bytes h = f.Get(0, 16);
    Need(!memcmp(h.data(), "SFCN", 4) && U32(&h[4]) == 3, "SWTFU_CN.dat has an unsupported format");
    // The last four bytes of the header block hold the size of the movie record in front of them.
    uint32_t end = 16 + U32(&h[8]), size = U32(&f.Get(end - 4, 4)[0]);
    Need(size >= 16 + 56 && size % 28 == 16 && size < 4096, "bad movie record");
    Bytes m = f.Get(end - 4 - size, size);
    v->w = U32(&m[0]); v->h = U32(&m[4]); v->frames = U32(&m[8]);
    Need(U32(&m[12]) == (size - 16) / 28 && v->w == 1280 && v->h == 720, "bad movie record");
    for (uint32_t i = 0; i < U32(&m[12]); ++i) {
        const uint8_t* q = &m[16 + i * 28];
        Mask k{ U32(q), U32(q + 4), U32(q + 8), U32(q + 12), U32(q + 16), U32(q + 20), Bytes() };
        uint32_t planes = i < 2 ? 1 : 2; // subtitles: letters, then letters with their dark edge
        Need(k.w && k.w <= 2048 && k.h && k.h <= 4096 && (i == 1 || (k.x + k.w <= v->w && k.y + k.h <= v->h)), "bad movie mask");
        k.px = f.Get(U32(q + 24), k.w * k.h * planes);
        if (i == 0) v->card = std::move(k); else if (i == 1) v->crawl = std::move(k); else v->subs.push_back(std::move(k));
    }
    return v;
}

// -------------------------------------------------------- asset composition
// String table: tab-separated UTF-16LE, fields optionally quoted, column 1 is English.
static Bytes ComposeTable(const Bytes& src, const std::unordered_map<std::string, std::wstring>& tr, uint32_t* hits) {
    Need(src.size() >= 2 && src[0] == 0xFF && src[1] == 0xFE, "string table without BOM");
    const wchar_t* s = (const wchar_t*)src.data();
    size_t n = src.size() / 2, i = 1;
    std::wstring out(s, 1);
    out.reserve(n);
    while (i < n) {
        size_t rec = i, fs = i, col = 0, f1s = 0, f1e = 0, cut = 0, cutEnd = 0;
        std::string id;
        for (;;) {
            // one field
            fs = i;
            if (i < n && s[i] == L'"') {
                for (++i; i < n; ++i)
                    if (s[i] == L'"') { if (i + 1 < n && s[i + 1] == L'"') ++i; else { ++i; break; } }
            }
            while (i < n && s[i] != L'\t' && s[i] != L'\n') ++i;
            size_t fe = i;
            if (col == 0) for (size_t k = fs; k < fe; ++k) id += (char)(s[k] < 128 ? s[k] : '?');
            if (col == 1) { f1s = fs; f1e = fe; }
            // Russian and Polish (columns 6 and 7) go empty: their fonts are dropped as well.
            if (col == 6) cut = fs;
            if (col == 6 || col == 7) cutEnd = fe;
            if (i < n && s[i] == L'\t') { ++i; ++col; continue; }
            if (i < n) ++i;
            break;
        }
        auto it = f1s ? tr.find(id) : tr.end();
        if (id == "LOCALE_BEGIN" || !cut) cut = cutEnd = i;
        while (cutEnd > cut && s[cutEnd - 1] == L'\r') --cutEnd;
        auto tail = [&](size_t from) {
            out.append(s + from, cut - from);
            if (cutEnd > cut) out += L'\t';
            out.append(s + cutEnd, i - cutEnd);
        };
        if (it == tr.end()) { tail(rec); continue; }
        ++*hits;
        out.append(s + rec, f1s - rec);
        const std::wstring& t = it->second;
        if (t.find_first_of(L"\t\r\n\",") != std::wstring::npos) {
            out += L'"';
            for (wchar_t c : t) { if (c == L'"') out += L'"'; out += c; }
            out += L'"';
        } else out += t;
        // Keep a CR that belongs to the line ending when English is the last column.
        if (f1e > f1s && s[f1e - 1] == L'\r') out += L'\r';
        tail(f1e);
    }
    const uint8_t* b = (const uint8_t*)out.data();
    return Bytes(b, b + out.size() * 2);
}

// Font metrics: code -> glyph index map followed by four UV corners per glyph.
static Bytes ComposeMetrics(const Bytes& src, const Font& f) {
    Need(src.size() > 0x44 && !memcmp(&src[0], "2D2Rtlum", 8) && !memcmp(&src[0x10], "font", 4), "bad font metrics");
    uint32_t nmap = U32(&src[0x34]), mapOff = U32(&src[0x38]) + 0x10, ng = U32(&src[0x3C]), uvOff = U32(&src[0x40]) + 0x10;
    Need(mapOff == 0x44 && (uint64_t)uvOff + 32ull * ng == src.size() && mapOff + nmap * 2 <= uvOff, "unexpected font metrics layout");
    Need(F32(&src[0x24]) == (float)f.sw && F32(&src[0x28]) == (float)f.sh, "unexpected font atlas size");
    uint32_t nmap2 = nmap;
    for (const Glyph& g : f.glyphs) nmap2 = std::max<uint32_t>(nmap2, g.code + 1u);
    uint32_t uv2 = (0x44 + nmap2 * 2 + 3) & ~3u, ng2 = ng + (uint32_t)f.glyphs.size();
    Bytes out(uv2 + 32 * ng2);
    memcpy(&out[0], &src[0], 0x44 + nmap * 2);
    // The game multiplies the corners by this size, so more texels per pixel do not make the text larger.
    PutF(&out[0x24], (float)f.tw / f.scale); PutF(&out[0x28], (float)f.th / f.scale);
    Put32(&out[0x34], nmap2); Put32(&out[0x3C], ng2); Put32(&out[0x40], uv2 - 0x10);
    float kx = (float)f.sw * f.scale / f.tw, ky = (float)f.sh * f.scale / f.th;
    for (uint32_t i = 0; i < ng * 4; ++i) {
        PutF(&out[uv2 + i * 8], F32(&src[uvOff + i * 8]) * kx);
        PutF(&out[uv2 + i * 8 + 4], F32(&src[uvOff + i * 8 + 4]) * ky);
    }
    for (size_t i = 0; i < f.glyphs.size(); ++i) {
        const Glyph& g = f.glyphs[i];
        Put16(&out[0x44 + g.code * 2], (uint16_t)(ng + i));
        float u0 = (float)g.x / f.tw, u1 = (float)(g.x + g.w) / f.tw, v0 = (float)g.y / f.th, v1 = (float)(g.y + g.h) / f.th;
        float q[8] = { u0, v0, u0, v1, u1, v1, u1, v0 };
        memcpy(&out[uv2 + 32 * (ng + i)], q, 32);
    }
    return out;
}

// One 4x4 BGRA block to DXT5. Used for the small button atlas that the game ships uncompressed.
static void EncodeBlock(const uint8_t* src, size_t pitch, uint8_t* out) {
    int px[16][4], hi = 0, lo = 255, l0 = -1, l1 = 9999, i0 = 0, i1 = 0;
    for (int i = 0; i < 16; ++i) {
        const uint8_t* p = src + (i / 4) * pitch + (i % 4) * 4;
        for (int k = 0; k < 4; ++k) px[i][k] = p[k];
        hi = std::max(hi, px[i][3]); lo = std::min(lo, px[i][3]);
        int l = px[i][0] + px[i][1] * 2 + px[i][2];
        if (px[i][3] && l > l0) { l0 = l; i0 = i; }
        if (px[i][3] && l < l1) { l1 = l; i1 = i; }
    }
    if (hi == lo) { if (hi < 255) ++hi; else --lo; }
    int a[8] = { hi, lo };
    for (int i = 1; i < 7; ++i) a[i + 1] = ((7 - i) * hi + i * lo) / 7;
    auto pack = [&](int i) { return ((px[i][2] * 31 + 127) / 255 << 11) | ((px[i][1] * 63 + 127) / 255 << 5) | ((px[i][0] * 31 + 127) / 255); };
    int c0 = pack(i0), c1 = pack(i1), c[4][3];
    if (c0 < c1) std::swap(c0, c1);
    for (int k = 0; k < 2; ++k) {
        int v = k ? c1 : c0, r = v >> 11, g = (v >> 5) & 63, b = v & 31;
        c[k][0] = (b << 3) | (b >> 2); c[k][1] = (g << 2) | (g >> 4); c[k][2] = (r << 3) | (r >> 2);
    }
    for (int j = 0; j < 3; ++j) { c[2][j] = (2 * c[0][j] + c[1][j]) / 3; c[3][j] = (c[0][j] + 2 * c[1][j]) / 3; }
    uint64_t abits = 0; uint32_t ci = 0;
    for (int i = 0; i < 16; ++i) {
        int best = 0, bd = 1 << 30;
        for (int k = 0; k < 8; ++k) { int d = abs(a[k] - px[i][3]); if (d < bd) { bd = d; best = k; } }
        abits |= (uint64_t)best << (3 * i);
        best = 0; bd = 1 << 30;
        for (int k = 0; k < 4; ++k) {
            int d = 0;
            for (int j = 0; j < 3; ++j) d += (c[k][j] - px[i][j]) * (c[k][j] - px[i][j]);
            if (d < bd) { bd = d; best = k; }
        }
        if (px[i][3]) ci |= (uint32_t)best << (2 * i);
    }
    out[0] = (uint8_t)hi; out[1] = (uint8_t)lo; memcpy(out + 2, &abits, 6);
    Put16(out + 8, (uint16_t)c0); Put16(out + 10, (uint16_t)c1); Put32(out + 12, ci);
}

// The original glyphs as BGRA, whatever the format of the texture.
static Bytes DecodeAtlas(const uint8_t* s, uint32_t w, uint32_t h, bool dxt, uint32_t cw, uint32_t ch) {
    Bytes o((size_t)cw * ch * 4);
    if (!dxt) {
        for (uint32_t y = 0; y < ch; ++y) memcpy(&o[(size_t)y * cw * 4], s + (size_t)y * w * 4, cw * 4);
        return o;
    }
    for (uint32_t y = 0; y < ch; ++y) for (uint32_t x = 0; x < cw; ++x) {
        const uint8_t* b = s + ((size_t)(y / 4) * ((w + 3) / 4) + x / 4) * 16;
        uint32_t i = (y & 3) * 4 + (x & 3);
        uint64_t bits = 0; memcpy(&bits, b + 2, 6);
        int k = (int)(bits >> (3 * i)) & 7, a0 = b[0], a1 = b[1];
        int al = k == 0 ? a0 : k == 1 ? a1 : a0 > a1 ? ((8 - k) * a0 + (k - 1) * a1) / 7
               : k == 6 ? 0 : k == 7 ? 255 : ((6 - k) * a0 + (k - 1) * a1) / 5;
        int c0 = U16(b + 8), c1 = U16(b + 10), j = (U32(b + 12) >> (2 * i)) & 3;
        auto part = [&](int c, int n) { int v = n == 0 ? c & 31 : n == 1 ? (c >> 5) & 63 : c >> 11; return n == 1 ? v << 2 | v >> 4 : v << 3 | v >> 2; };
        uint8_t* p = &o[((size_t)y * cw + x) * 4];
        for (int n = 0; n < 3; ++n) {
            int u = part(c0, n), v = part(c1, n);
            p[n] = (uint8_t)(j == 0 ? u : j == 1 ? v : j == 2 ? (2 * u + v) / 3 : (u + 2 * v) / 3);
        }
        p[3] = (uint8_t)al;
    }
    return o;
}

// Bicubic enlargement with colours weighted by alpha, so transparent texels do not darken the edges.
static Bytes Enlarge(const Bytes& s, uint32_t w, uint32_t h, uint32_t k) {
    std::vector<float> wt(k * 4);
    for (uint32_t i = 0; i < k; ++i) for (int t = 0; t < 4; ++t) {
        float f = (i + .5f) / k - .5f, fr = f - floorf(f), d = fabsf(fr - (t - 1));
        wt[i * 4 + t] = d <= 1 ? 1.5f * d * d * d - 2.5f * d * d + 1 : d < 2 ? -.5f * d * d * d + 2.5f * d * d - 4 * d + 2 : 0;
    }
    auto base = [&](uint32_t v) { return (int)(v / k) + ((v % k + .5f) / k < .5f ? -1 : 0); };
    std::vector<float> m((size_t)w * k * h * 4);
    for (uint32_t y = 0; y < h; ++y) for (uint32_t x = 0; x < w * k; ++x) for (int t = 0; t < 4; ++t) {
        int sx = std::min<int>(std::max(base(x) + t - 1, 0), w - 1);
        const uint8_t* p = &s[((size_t)y * w + sx) * 4]; float f = wt[x % k * 4 + t], a = p[3] * f;
        float* q = &m[((size_t)y * w * k + x) * 4];
        for (int n = 0; n < 3; ++n) q[n] += p[n] * a;
        q[3] += a;
    }
    Bytes o((size_t)w * k * h * k * 4);
    for (uint32_t y = 0; y < h * k; ++y) for (uint32_t x = 0; x < w * k; ++x) {
        float v[4] = {};
        for (int t = 0; t < 4; ++t) {
            int sy = std::min<int>(std::max(base(y) + t - 1, 0), h - 1);
            const float* q = &m[((size_t)sy * w * k + x) * 4]; float f = wt[y % k * 4 + t];
            for (int n = 0; n < 4; ++n) v[n] += q[n] * f;
        }
        uint8_t* p = &o[((size_t)y * w * k + x) * 4];
        for (int n = 0; n < 3; ++n) p[n] = (uint8_t)std::min(std::max(v[3] > .5f ? v[n] / v[3] : 0, 0.f), 255.f);
        p[3] = (uint8_t)std::min(std::max(v[3] + .5f, 0.f), 255.f);
    }
    return o;
}

// Font atlas: the original texture stays in the top-left corner, new glyphs surround it.
static Bytes ComposeAtlas(const Bytes& src, const Font& f, File& dat) {
    Need(src.size() > 128 && !memcmp(&src[0], "DDS ", 4), "font atlas is not DDS");
    uint32_t h = U32(&src[12]), w = U32(&src[16]), dp = f.tw / 4 * 16;
    Need(w >= f.sw && h >= f.sh && w <= f.sw + 1 && h <= f.sh + 1, "unexpected font atlas dimensions");
    Bytes px = dat.Get(f.off, f.size), out(128 + f.size);
    memcpy(&out[0], &src[0], 128);
    memcpy(&out[128], px.data(), px.size());
    bool dxt = !memcmp(&src[84], "DXT5", 4);
    if (dxt && f.scale == 1) {
        uint32_t sp = (w + 3) / 4 * 16;
        Need(src.size() >= 128 + sp * ((h + 3) / 4), "short font atlas");
        for (uint32_t y = 0; y < f.sh / 4; ++y) memcpy(&out[128 + y * dp], &src[128 + y * sp], f.sw / 4 * 16);
    } else {
        Need(dxt ? src.size() >= 128 + (w + 3) / 4 * 16 * ((h + 3) / 4)
                 : U32(&src[88]) == 32 && U32(&src[92]) == 0xFF0000 && src.size() >= 128 + w * h * 4, "unsupported font atlas format");
        Bytes big = DecodeAtlas(&src[128], w, h, dxt, f.sw, f.sh);
        if (f.scale > 1) big = Enlarge(big, f.sw, f.sh, f.scale);
        uint32_t bw = f.sw * f.scale, bh = f.sh * f.scale;
        for (uint32_t y = 0; y < bh / 4; ++y)
            for (uint32_t x = 0; x < bw / 4; ++x)
                EncodeBlock(&big[((size_t)y * 4 * bw + x * 4) * 4], (size_t)bw * 4, &out[128 + y * dp + x * 16]);
        // Same header fields as the DXT5 atlases in the game.
        memset(&out[76], 0, 32);
        Put32(&out[76], 32); Put32(&out[80], 4); memcpy(&out[84], "DXT5", 4);
        Put32(&out[8], 0x81007);
    }
    Put32(&out[12], f.th); Put32(&out[16], f.tw);
    if (U32(&out[20])) Put32(&out[20], f.size);
    return out;
}

// ------------------------------------------------------------ virtual packs
struct Segment { uint32_t at, size, off; std::shared_ptr<File> file; std::shared_ptr<Bytes> mem; };
struct Pack {
    std::shared_ptr<File> orig;
    std::vector<Segment> seg;
    uint32_t size = 0;
    bool Read(uint32_t off, uint8_t* dst, uint32_t n) {
        auto it = std::upper_bound(seg.begin(), seg.end(), off, [](uint32_t o, const Segment& s) { return o < s.at; });
        if (it != seg.begin()) --it;
        memset(dst, 0, n);
        for (; it != seg.end() && it->at < off + n; ++it) {
            uint32_t a = std::max(off, it->at), b = std::min(off + n, it->at + it->size);
            if (a >= b) continue;
            if (it->mem) memcpy(dst + (a - off), it->mem->data() + (a - it->at), b - a);
            else if (!it->file->Read(it->off + (a - it->at), dst + (a - off), b - a)) return false;
        }
        return true;
    }
};

static std::unique_ptr<Data> g_data;
static bool g_dataTried = false;
static SRWLOCK g_buildLock = SRWLOCK_INIT, g_packLock = SRWLOCK_INIT;
static std::unordered_map<HANDLE, std::shared_ptr<Pack>> g_packs;
static std::map<uint64_t, Segment> g_composed;

// Composed assets are identical in every pack, so each is built once and kept in a cache file.
static Segment Composed(uint64_t key, const Bytes* content) {
    auto it = g_composed.find(key);
    if (it != g_composed.end()) return it->second;
    char name[64]; sprintf_s(name, "SWTFU_CN\\cache\\%016llx.bin", key);
    std::string path = std::string(g_dir) + name;
    Segment s{};
    auto f = std::make_shared<File>();
    if (content) {
        std::string tmp = path + ".tmp";
        HANDLE h = o_CreateFileA(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        DWORD wr = 0;
        uint64_t sum = Hash(content->data(), content->size());
        bool ok = h != INVALID_HANDLE_VALUE && ::WriteFile(h, content->data(), (DWORD)content->size(), &wr, nullptr) &&
                  wr == content->size() && ::WriteFile(h, &sum, 8, &wr, nullptr) && wr == 8;
        if (h != INVALID_HANDLE_VALUE) o_CloseHandle(h);
        if (ok && ::MoveFileExA(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING) && f->Open(path.c_str())) {
            s.file = f;
        } else {
            s.mem = std::make_shared<Bytes>(*content);
        }
        s.size = (uint32_t)content->size();
    } else {
        if (!f->Open(path.c_str()) || f->size < 8) return s;
        Bytes b = f->Get(0, f->size);
        uint64_t sum; memcpy(&sum, &b[b.size() - 8], 8);
        if (Hash(b.data(), b.size() - 8) != sum) return s;
        s.file = f; s.size = f->size - 8;
    }
    g_composed[key] = s;
    return s;
}

static bool EndsWith(const std::string& s, const char* e) {
    size_t n = strlen(e);
    return s.size() >= n && !s.compare(s.size() - n, n, e);
}

// Cache files belong to one data file; drop them when SWTFU_CN.dat changes.
static void PrepareCache(uint64_t id) {
    std::string dir = std::string(g_dir) + "SWTFU_CN\\cache\\", tag = dir + "id.txt";
    CreateDirectoryA(dir.c_str(), nullptr);
    char want[24], have[24] = {};
    sprintf_s(want, "%016llx", id);
    if (FILE* f = fopen(tag.c_str(), "r")) { fgets(have, sizeof have, f); fclose(f); }
    if (!strcmp(want, have)) return;
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA((dir + "????????????????.bin").c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do DeleteFileA((dir + fd.cFileName).c_str()); while (FindNextFileA(h, &fd));
        FindClose(h);
    }
    if (FILE* f = fopen(tag.c_str(), "w")) { fputs(want, f); fclose(f); }
}

static std::shared_ptr<Pack> BuildPack(const char* path) {
    if (!g_dataTried) {
        g_dataTried = true;
        g_data = LoadData();
        PrepareCache(g_data->id);
        Log("data loaded: %u tables, %u fonts", (unsigned)g_data->tables.size(), (unsigned)g_data->fonts.size());
    }
    Need(!!g_data, "localized data unavailable");
    auto of = std::make_shared<File>();
    Need(of->Open(path), "cannot open pack");
    Bytes hd = of->Get(0, 0x50);
    uint32_t n = U32(&hd[8]), nameOff = 0x50 + U32(&hd[0x18]), idx = U32(&hd[0x20]), data = U32(&hd[0x24]);
    Need(!memcmp(&hd[0], "kaPA", 4) && U32(&hd[4]) == 5, "unknown pack format");
    Need(n && n < 100000 && idx <= data && data <= of->size && nameOff < idx && n * 64 < idx && idx + n * 16 <= data, "bad pack header");
    uint32_t tab = idx - n * 64;
    auto head = std::make_shared<Bytes>(of->Get(0, data));
    std::vector<std::string> names; std::vector<uint32_t> off(n), size(n);
    { // the name list starts with a banner string
        const char* p = (const char*)head->data() + nameOff, *e = (const char*)head->data() + tab;
        while (p < e && names.size() < n + 1) { size_t l = strnlen(p, e - p); names.emplace_back(p, l); p += l + 1; }
        Need(names.size() == n + 1, "bad name table");
        names.erase(names.begin());
    }
    for (uint32_t i = 0; i < n; ++i) {
        size[i] = U32(&(*head)[tab + i * 64 + 40]);
        Need(U32(&(*head)[tab + i * 64 + 44]) == size[i], "compressed asset");
        off[i] = U32(&(*head)[idx + i * 16 + 4]);
        Need(U32(&(*head)[idx + i * 16]) == i && (uint64_t)data + off[i] + size[i] <= of->size && !(off[i] & 15), "bad asset index");
        Need(!i || off[i] == ((off[i - 1] + size[i - 1] + 15) & ~15u), "assets are not contiguous");
    }
    std::vector<Segment> rep(n);
    std::vector<uint32_t> spare;
    int64_t grow = 0; uint32_t changed = 0;
    auto pad = [](uint32_t v) { return (int64_t)((v + 15) & ~15u); };
    for (uint32_t i = 0; i < n; ++i) {
        std::string nm = Lower(names[i]);
        auto t = g_data->tables.find(nm);
        auto m = g_data->metrics.find(nm), a = g_data->atlases.find(nm);
        auto w = g_data->files.find(nm);
        if (t == g_data->tables.end() && m == g_data->metrics.end() && a == g_data->atlases.end() && w == g_data->files.end()) {
            // Atlases of other languages are unused while the game runs in English; their space holds the new data.
            if (EndsWith(nm, ".dds") && size[i] > 4096 && (nm.find("/fonts/ru/") != std::string::npos ||
                nm.find("/fonts/pl/") != std::string::npos || nm.find("/pcdx/ru_") != std::string::npos ||
                nm.find("/pcdx/pl_") != std::string::npos || EndsWith(nm, "_kbandmouse_de.dds") ||
                EndsWith(nm, "_kbandmouse_es.dds") || EndsWith(nm, "_kbandmouse_fr.dds") ||
                EndsWith(nm, "_kbandmouse_it.dds"))) spare.push_back(i);
            continue;
        }
        Bytes src = of->Get(data + off[i], size[i]);
        uint64_t key = Hash(src.data(), src.size(), Hash(nm.data(), nm.size(), g_data->id));
        Segment s = Composed(key, nullptr);
        if (!s.size) {
            Bytes out;
            if (t != g_data->tables.end()) {
                uint32_t hits = 0;
                out = ComposeTable(src, t->second, &hits);
                Log("%s: %u of %u strings applied", names[i].c_str(), hits, (unsigned)t->second.size());
            } else if (w != g_data->files.end()) out = w->second;
            else if (m != g_data->metrics.end()) out = ComposeMetrics(src, g_data->fonts[m->second]);
            else out = ComposeAtlas(src, g_data->fonts[a->second], g_data->file);
            s = Composed(key, &out);
        }
        rep[i] = s; ++changed;
        grow += pad(s.size) - pad(size[i]);
    }
    if (!changed) return nullptr;
    // Keep the total file size: shrink unused atlases, and give the remainder to one of them.
    int filler = -1;
    static std::shared_ptr<Bytes> tiny;
    if (!tiny) {
        tiny = std::make_shared<Bytes>(192);
        uint8_t* p = tiny->data();
        memcpy(p, "DDS ", 4); Put32(p + 4, 124); Put32(p + 8, 0x1007); Put32(p + 12, 4); Put32(p + 16, 4);
        Put32(p + 76, 32); Put32(p + 80, 0x41); Put32(p + 88, 32);
        Put32(p + 92, 0xFF0000); Put32(p + 96, 0xFF00); Put32(p + 100, 0xFF); Put32(p + 104, 0xFF000000); Put32(p + 108, 0x1000);
    }
    std::sort(spare.begin(), spare.end(), [&](uint32_t x, uint32_t y) { return size[x] > size[y]; });
    for (uint32_t i : spare) {
        if (filler >= 0 && grow <= 0) break;
        rep[i].mem = tiny; rep[i].size = (uint32_t)tiny->size();
        grow += pad(rep[i].size) - pad(size[i]);
        filler = (int)i;
    }
    if (filler < 0 || grow > 0) { Log("localized data is %lld bytes too large", (long long)grow); throw Fail{ "not enough room" }; }
    auto pk = std::make_shared<Pack>();
    pk->orig = of; pk->size = of->size;
    pk->seg.push_back(Segment{ 0, data, 0, nullptr, head });
    uint32_t at = 0;
    for (uint32_t i = 0; i < n; ++i) {
        Segment s = rep[i];
        uint32_t sz = s.size;
        if (!s.size) { s.file = of; s.off = data + off[i]; s.size = sz = size[i]; }
        if ((int)i == filler) sz += (uint32_t)-grow;
        Put32(&(*head)[tab + i * 64 + 40], sz); Put32(&(*head)[tab + i * 64 + 44], sz);
        Put32(&(*head)[idx + i * 16 + 4], at);
        s.at = data + at;
        // Merge untouched neighbours, including the padding between them.
        Segment& b = pk->seg.back();
        if (s.file == of && b.file == of && !b.mem && s.off - b.off == s.at - b.at) b.size = s.at + s.size - b.at;
        else if (s.size) pk->seg.push_back(s);
        at = (at + sz + 15) & ~15u;
    }
    uint32_t end = (off[n - 1] + size[n - 1] + 15) & ~15u;
    Need(at == end, "layout size mismatch");
    if (data + end < of->size) pk->seg.push_back(Segment{ data + end, of->size - data - end, data + end, of, nullptr });
    Log("%s: %u assets replaced, %u segments", path, changed, (unsigned)pk->seg.size());
    return pk;
}

// ------------------------------------------------------------------- hooks
static std::shared_ptr<Pack> Find(HANDLE h) {
    AcquireSRWLockShared(&g_packLock);
    auto it = g_packs.find(h);
    std::shared_ptr<Pack> p = it == g_packs.end() ? nullptr : it->second;
    ReleaseSRWLockShared(&g_packLock);
    return p;
}

static bool PatchBink();
static HANDLE WINAPI h_CreateFileA(LPCSTR name, DWORD access, DWORD share, LPSECURITY_ATTRIBUTES sa, DWORD disp, DWORD flags, HANDLE tmpl) {
    if (!o_BinkDoFrame) PatchBink(); // binkw32.dll came later than this DLL
    bool pack = false;
    if (name && !(access & (GENERIC_WRITE | FILE_WRITE_DATA))) {
        size_t l = strlen(name);
        pack = l > 6 && !_stricmp(name + l - 6, "_pc.lp");
    }
    static LONG seen = 0; // the first few names show in the log whether the game's file access arrives here
    if (name && seen < 5 && InterlockedIncrement(&seen) <= 5) Log("open: %s", name);
    if (pack) share |= FILE_SHARE_READ;
    HANDLE h = o_CreateFileA(name, access, share, sa, disp, flags, tmpl);
    DWORD err = GetLastError();
    if (h == INVALID_HANDLE_VALUE) return h;
    if (!pack && !Find(h)) { SetLastError(err); return h; }
    std::shared_ptr<Pack> p;
    if (pack) {
        AcquireSRWLockExclusive(&g_buildLock);
        try { p = BuildPack(name); }
        catch (const Fail& f) { Log("%s: original data used (%s)", name, f.why); }
        catch (const std::exception& e) { Log("%s: original data used (%s)", name, e.what()); }
        ReleaseSRWLockExclusive(&g_buildLock);
    }
    AcquireSRWLockExclusive(&g_packLock);
    if (p) g_packs[h] = p; else g_packs.erase(h);
    ReleaseSRWLockExclusive(&g_packLock);
    SetLastError(err);
    return h;
}

static bool Serve(Pack& p, uint32_t off, void* buf, DWORD n, DWORD* got) {
    *got = off >= p.size ? 0 : std::min<uint32_t>(n, p.size - off);
    return !*got || p.Read(off, (uint8_t*)buf, *got);
}

static BOOL WINAPI h_ReadFile(HANDLE h, LPVOID buf, DWORD n, LPDWORD read, LPOVERLAPPED ov) {
    std::shared_ptr<Pack> p = Find(h);
    if (!p) return o_ReadFile(h, buf, n, read, ov);
    DWORD got = 0;
    // Without OVERLAPPED the position is the file pointer of the real handle: the C runtime moves it with
    // SetFilePointer (fseek, ftell), and the virtual pack has the same size as the original.
    LARGE_INTEGER at{};
    if (ov) { at.LowPart = ov->Offset; at.HighPart = (LONG)ov->OffsetHigh; }
    else if (!SetFilePointerEx(h, LARGE_INTEGER{}, &at, FILE_CURRENT)) return FALSE;
    bool ok = at.HighPart == 0 && Serve(*p, at.LowPart, buf, n, &got);
    if (!ok) { SetLastError(ERROR_READ_FAULT); return FALSE; }
    if (read) *read = got;
    if (ov) {
        if (!got && n) { ov->Internal = 0xC0000011; ov->InternalHigh = 0; SetLastError(ERROR_HANDLE_EOF); return FALSE; }
        ov->Internal = 0; ov->InternalHigh = got;
        if (ov->hEvent) SetEvent((HANDLE)((ULONG_PTR)ov->hEvent & ~(ULONG_PTR)1));
    } else {
        at.QuadPart += got;
        if (!SetFilePointerEx(h, at, nullptr, FILE_BEGIN)) return FALSE;
    }
    SetLastError(ERROR_SUCCESS);
    return TRUE;
}

struct Completion { LPOVERLAPPED ov; LPOVERLAPPED_COMPLETION_ROUTINE fn; DWORD got; };
static void CALLBACK CompleteApc(ULONG_PTR a) {
    Completion c = *(Completion*)a;
    delete (Completion*)a;
    c.fn(ERROR_SUCCESS, c.got, c.ov);
}

static BOOL WINAPI h_ReadFileEx(HANDLE h, LPVOID buf, DWORD n, LPOVERLAPPED ov, LPOVERLAPPED_COMPLETION_ROUTINE fn) {
    std::shared_ptr<Pack> p = Find(h);
    if (!p || !ov || !fn) return o_ReadFileEx(h, buf, n, ov, fn);
    DWORD got = 0;
    if (ov->OffsetHigh || !Serve(*p, ov->Offset, buf, n, &got)) { SetLastError(ERROR_READ_FAULT); return FALSE; }
    if (!got && n) { SetLastError(ERROR_HANDLE_EOF); return FALSE; }
    ov->Internal = 0; ov->InternalHigh = got;
    if (!QueueUserAPC(CompleteApc, GetCurrentThread(), (ULONG_PTR)new Completion{ ov, fn, got })) return FALSE;
    SetLastError(ERROR_SUCCESS);
    return TRUE;
}

static BOOL WINAPI h_CloseHandle(HANDLE h) {
    if (!Find(h)) return o_CloseHandle(h);
    AcquireSRWLockExclusive(&g_packLock);
    std::shared_ptr<Pack> keep;
    auto it = g_packs.find(h);
    if (it != g_packs.end()) { keep = it->second; g_packs.erase(it); }
    ReleaseSRWLockExclusive(&g_packLock);
    return o_CloseHandle(h);
}

// kernel32 forwards these functions with "jmp [slot]". Changing the slot catches every caller,
// including modules whose import table is rewritten after this DLL has started.
struct Slot { void** at; void* old; };
static Slot g_slots[4];
static bool SetSlot(void** at, void* fn) {
    DWORD prot;
    if (!VirtualProtect(at, sizeof(void*), PAGE_READWRITE, &prot)) return false;
    InterlockedExchangePointer(at, fn);
    VirtualProtect(at, sizeof(void*), prot, &prot);
    return true;
}
static int PatchKernel(HMODULE k) {
    struct { const char* name; void* hook; void** orig; } t[] = {
        { "CreateFileA", (void*)h_CreateFileA, (void**)&o_CreateFileA }, { "ReadFile", (void*)h_ReadFile, (void**)&o_ReadFile },
        { "ReadFileEx", (void*)h_ReadFileEx, (void**)&o_ReadFileEx }, { "CloseHandle", (void*)h_CloseHandle, (void**)&o_CloseHandle } };
    Slot s[4];
    for (int i = 0; i < 4; ++i) { // all or nothing
        const uint8_t* p = (const uint8_t*)GetProcAddress(k, t[i].name);
        if (p && p[0] == 0x8B && p[1] == 0xFF) p += 2;
        if (!p || p[0] != 0xFF || p[1] != 0x25) return 0;
        memcpy(&s[i].at, p + 2, 4);
        s[i].old = *s[i].at;
    }
    for (int i = 0; i < 4; ++i) *t[i].orig = s[i].old;
    for (int i = 0; i < 4; ++i) {
        if (SetSlot(s[i].at, t[i].hook)) { g_slots[i] = s[i]; continue; }
        while (i--) { SetSlot(g_slots[i].at, g_slots[i].old); g_slots[i].at = nullptr; }
        return 0;
    }
    return 4;
}

static int PatchImports(HMODULE mod) {
    if (!mod) return 0;
    uint8_t* b = (uint8_t*)mod;
    auto nt = (IMAGE_NT_HEADERS*)(b + ((IMAGE_DOS_HEADER*)b)->e_lfanew);
    auto& dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (!dir.VirtualAddress) return 0;
    struct { const char* name; void* fn; } hooks[] = {
        { "CreateFileA", (void*)h_CreateFileA }, { "ReadFile", (void*)h_ReadFile },
        { "ReadFileEx", (void*)h_ReadFileEx }, { "CloseHandle", (void*)h_CloseHandle } };
    int done = 0;
    for (auto d = (IMAGE_IMPORT_DESCRIPTOR*)(b + dir.VirtualAddress); d->Name; ++d) {
        if (_stricmp((char*)b + d->Name, "KERNEL32.dll") || !d->OriginalFirstThunk) continue;
        auto nm = (IMAGE_THUNK_DATA*)(b + d->OriginalFirstThunk);
        auto fn = (IMAGE_THUNK_DATA*)(b + d->FirstThunk);
        for (; nm->u1.AddressOfData; ++nm, ++fn) {
            if (IMAGE_SNAP_BY_ORDINAL(nm->u1.Ordinal)) continue;
            const char* s = (const char*)((IMAGE_IMPORT_BY_NAME*)(b + nm->u1.AddressOfData))->Name;
            for (auto& k : hooks) if (!strcmp(s, k.name)) {
                DWORD old;
                if (VirtualProtect(&fn->u1.Function, 4, PAGE_READWRITE, &old)) {
                    fn->u1.Function = (DWORD)(ULONG_PTR)k.fn;
                    VirtualProtect(&fn->u1.Function, 4, old, &old);
                    ++done;
                }
            }
        }
    }
    return done;
}

// ------------------------------------------------------------ opening movie
// binkw32.dll decodes into buffers of the caller. After each frame of the opening movie the English text is
// painted over with Chinese text. The decoder predicts the next frame from this one, so the decoded picture
// is put back before it runs again.
struct BinkPlane { int32_t allocate; uint8_t* data; uint32_t pitch; };
struct BinkBuffers { int32_t total; uint32_t yw, yh, cw, ch, frame; BinkPlane set[2][4]; }; // Y, cR, cB, alpha

// Frame numbers count from 0. The crawl lies on a plane: a row y of the picture shows the point
// 1 / (y + HORIZON) of it, and the text moves along the plane at constant speed.
static const uint32_t CARD0 = 30, CARD1 = 156, CLEAN = 440, LOGO_GONE = 540, CRAWL1 = 2720, FADE0 = 2540, FADE1 = 2700;
static const uint32_t SPLIT = 500, TOP = 136, FAR_END = 290;
static const float HORIZON = 78.f, WIDTH = 1.235f, CENTRE = 638.5f, START = 0.001497f, SPEED = 1.844e-6f, START_FRAME = 585.f;
static const float DEPTH = 731000.f; // texels per unit of 1 / (y + HORIZON)

struct Overlay {
    std::unique_ptr<Movie> movie;
    const uint32_t* bink = nullptr;
    Bytes kept[3], sky[3];
    std::vector<float> sum; // summed area table of the crawl
    uint32_t last = 0, set = 0;
    bool painted = false, failed = false, skyA = false, skyB = false;
};
static Overlay g_ov;

static void CopyPlane(Bytes& to, const BinkPlane& p, uint32_t w, uint32_t y0, uint32_t y1) {
    for (uint32_t y = y0; y < y1; ++y) memcpy(&to[y * w], p.data + y * p.pitch, w);
}
static void PutPlane(const BinkPlane& p, const Bytes& from, uint32_t w, uint32_t y0, uint32_t y1) {
    for (uint32_t y = y0; y < y1; ++y) memcpy(p.data + y * p.pitch, &from[y * w], w);
}
static uint8_t Mix(uint8_t a, float b, float k) { return (uint8_t)(a + (b - a) * k + .5f); }

// Blends a coverage map of the whole picture (rows y0 to y1, both even) with one colour.
static void Blend(const BinkPlane* p, const std::vector<float>& a, uint32_t w, uint32_t y0, uint32_t y1, float Y, float cr, float cb) {
    for (uint32_t y = y0; y < y1; ++y) {
        uint8_t* d = p[0].data + y * p[0].pitch;
        for (uint32_t x = 0; x < w; ++x) if (a[y * w + x] > 0) d[x] = Mix(d[x], Y, a[y * w + x]);
    }
    for (uint32_t y = y0 / 2; y < y1 / 2; ++y) {
        uint8_t *r = p[1].data + y * p[1].pitch, *b = p[2].data + y * p[2].pitch;
        for (uint32_t x = 0; x < w / 2; ++x) {
            const float* q = &a[y * 2 * w + x * 2];
            float k = (q[0] + q[1] + q[w] + q[w + 1]) / 4;
            if (k > 0) { r[x] = Mix(r[x], cr, k); b[x] = Mix(b[x], cb, k); }
        }
    }
}

static void DrawMask(std::vector<float>& a, const Mask& m, uint32_t plane, uint32_t w, float k) {
    const uint8_t* s = &m.px[plane * m.w * m.h];
    for (uint32_t y = 0; y < m.h; ++y) for (uint32_t x = 0; x < m.w; ++x) a[(m.y + y) * w + m.x + x] = s[y * m.w + x] * k / 255.f;
}

static void DrawCrawl(std::vector<float>& a, const Mask& m, uint32_t w, uint32_t h, uint32_t n) {
    const uint32_t W = m.w + 1;
    if (g_ov.sum.empty()) {
        g_ov.sum.assign((size_t)W * (m.h + 1), 0.f);
        for (uint32_t y = 0; y < m.h; ++y) { // per column only: rows are summed after the vertical filter
            for (uint32_t x = 0; x < m.w; ++x) g_ov.sum[(y + 1) * W + x] = g_ov.sum[y * W + x] + m.px[y * m.w + x] / 255.f;
        }
    }
    float head = START + SPEED * ((float)n - START_FRAME);
    float fade = n <= FADE0 ? 1.f : n >= FADE1 ? 0.f : (float)(FADE1 - n) / (FADE1 - FADE0);
    std::vector<float> line(W);
    auto at = [&](float y) { return std::min(std::max((head - 1 / (y + HORIZON)) * DEPTH, 0.f), (float)m.h); };
    for (uint32_t y = TOP; y < h; ++y) {
        float t0 = at((float)y), t1 = at((float)y + 1);
        if (t1 - t0 < 1e-3f) continue;
        uint32_t i0 = std::min((uint32_t)t0, m.h - 1), i1 = std::min((uint32_t)t1, m.h - 1);
        float f0 = t0 - i0, f1 = t1 - i1, total = 0;
        const float *p0 = &g_ov.sum[i0 * W], *p1 = &g_ov.sum[i1 * W];
        // Rows partly outside the text keep the full footprint as the divisor.
        float foot = (1 / (y + HORIZON) - 1 / (y + 1 + HORIZON)) * DEPTH;
        for (uint32_t x = 0; x < m.w; ++x) {
            line[x] = total;
            total += (p1[x] + (p1[x + W] - p1[x]) * f1 - p0[x] - (p0[x + W] - p0[x]) * f0) / foot;
        }
        line[m.w] = total;
        float width = WIDTH * (y + .5f + HORIZON), step = m.w / width, left = CENTRE - width / 2;
        float k = fade * std::min(1.f, (float)(y - TOP) / (FAR_END - TOP)) / step;
        auto col = [&](float u) {
            u = std::min(std::max(u, 0.f), (float)m.w);
            uint32_t i = std::min((uint32_t)u, m.w - 1);
            return line[i] + (line[i + 1] - line[i]) * (u - i);
        };
        uint32_t x0 = (uint32_t)std::max(0.f, left), x1 = std::min(w, (uint32_t)(left + width) + 2);
        float prev = col((x0 - left) * step);
        for (uint32_t x = x0; x < x1; ++x) {
            float next = col((x + 1 - left) * step);
            a[y * w + x] = std::min(1.f, (next - prev) * k);
            prev = next;
        }
    }
}

static void PaintFrame(const BinkPlane* p, uint32_t n) {
    const Movie& m = *g_ov.movie;
    const uint32_t w = m.w, h = m.h, cw = w / 2, ch = h / 2;
    auto keep = [&](Bytes* to, uint32_t y0, uint32_t y1) {
        for (int i = 0; i < 3; ++i) to[i].resize(i ? cw * ch : w * h);
        CopyPlane(to[0], p[0], w, y0, y1);
        for (int i = 1; i < 3; ++i) CopyPlane(to[i], p[i], cw, y0 / 2, y1 / 2);
    };
    const Mask* sub = nullptr;
    for (const Mask& s : m.subs) if (n >= s.from && n < s.to) sub = &s;
    bool card = n >= CARD0 && n < CARD1, crawl = n > CLEAN && n < CRAWL1;
    if (n == CLEAN) { keep(g_ov.sky, 0, h); g_ov.skyA = true; }
    if (n == LOGO_GONE && g_ov.skyA) { keep(g_ov.sky, 0, SPLIT); g_ov.skyB = true; }
    if (crawl && !(n < LOGO_GONE ? g_ov.skyA : g_ov.skyB)) crawl = false;
    if (!sub && !card && !crawl) return;
    keep(g_ov.kept, 0, h);
    g_ov.painted = true;
    std::vector<float> a((size_t)w * h);
    if (card) {
        uint8_t peak = 16;
        for (uint32_t y = 260; y < 456; ++y) for (uint32_t x = 100; x < 1184; ++x) peak = std::max(peak, p[0].data[y * p[0].pitch + x]);
        for (uint32_t y = 0; y < h; ++y) memset(p[0].data + y * p[0].pitch, 16, w);
        for (int i = 1; i < 3; ++i) for (uint32_t y = 0; y < ch; ++y) memset(p[i].data + y * p[i].pitch, 128, cw);
        DrawMask(a, m.card, 0, w, std::min(1.f, (peak - 16) / 95.f)); // follows the fade of the original
        Blend(p, a, w, 0, h, 98, 84, 170);
    } else if (crawl) {
        uint32_t y0 = n < LOGO_GONE ? SPLIT : 0;
        PutPlane(p[0], g_ov.sky[0], w, y0, h);
        for (int i = 1; i < 3; ++i) PutPlane(p[i], g_ov.sky[i], cw, y0 / 2, ch);
        DrawCrawl(a, m.crawl, w, h, n);
        Blend(p, a, w, 0, h, 175, 160, 60);
    } else {
        float k = std::min(1.f, std::min(n - sub->from + 1, sub->to - n) / 5.f);
        uint32_t y0 = sub->y & ~1u, y1 = std::min(h, (sub->y + sub->h + 1) & ~1u);
        DrawMask(a, *sub, 1, w, k);
        Blend(p, a, w, y0, y1, 16, 128, 128);
        DrawMask(a, *sub, 0, w, k);
        Blend(p, a, w, y0, y1, 225, 128, 128);
    }
}

static int32_t __stdcall h_BinkDoFrame(uint32_t* bink) {
    Overlay& o = g_ov;
    BinkBuffers* b = bink ? *(BinkBuffers**)((uint8_t*)bink + 0xBC) : nullptr;
    bool ours = false;
    if (bink && b && bink[0] == 1280 && bink[1] == 720 && !o.failed) {
        if (!o.movie) {
            try { o.movie = LoadMovie(); }
            catch (const Fail& f) { o.failed = true; Log("opening movie: original text kept (%s)", f.why); }
            catch (const std::exception& e) { o.failed = true; Log("opening movie: original text kept (%s)", e.what()); }
        }
        ours = o.movie && bink[2] == o.movie->frames && b->yw >= 1280 && b->yh >= 720 && b->total >= 1 && b->total <= 2;
    }
    if (!ours) return o_BinkDoFrame(bink);
    uint32_t n = bink[3] - 1;
    if (bink != o.bink || n < o.last) { // a new playback
        if (n == 0) Log("opening movie: Chinese text on");
        if (bink != o.bink || n == 0) o.painted = false;
        o.skyA = o.skyB = false;
    }
    o.bink = bink; o.last = n;
    if (o.painted && o.set < (uint32_t)b->total) {
        const BinkPlane* p = b->set[o.set];
        if (p[0].data && p[1].data && p[2].data) {
            PutPlane(p[0], o.kept[0], 1280, 0, 720);
            for (int i = 1; i < 3; ++i) PutPlane(p[i], o.kept[i], 640, 0, 360);
        }
    }
    o.painted = false;
    int32_t r = o_BinkDoFrame(bink);
    o.set = b->frame;
    if (o.set < (uint32_t)b->total) {
        const BinkPlane* p = b->set[o.set];
        if (p[0].data && p[1].data && p[2].data) {
            try { PaintFrame(p, n); }
            catch (const std::exception&) { o.failed = !o.painted; }
        }
    }
    if (n + 1 >= CRAWL1 && !o.sum.empty()) std::vector<float>().swap(o.sum);
    return r;
}

// Replaces the first instructions of BinkDoFrame (push ebp; mov ebp, esp; and esp, -8) with a jump.
static bool PatchBink() {
    static volatile LONG tried = 0;
    HMODULE m = GetModuleHandleA("binkw32.dll");
    uint8_t* p = m ? (uint8_t*)GetProcAddress(m, "_BinkDoFrame@4") : nullptr;
    static const uint8_t want[6] = { 0x55, 0x8B, 0xEC, 0x83, 0xE4, 0xF8 };
    if (!p || InterlockedExchange(&tried, 1) || memcmp(p, want, 6)) return false;
    uint8_t* t = (uint8_t*)VirtualAlloc(nullptr, 16, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!t) return false;
    memcpy(t, p, 6);
    t[6] = 0xE9; Put32(t + 7, (uint32_t)(p + 6 - (t + 11)));
    DWORD old;
    if (!VirtualProtect(t, 16, PAGE_EXECUTE_READ, &old) || !VirtualProtect(p, 6, PAGE_EXECUTE_READWRITE, &old)) return false;
    o_BinkDoFrame = (BinkDoFrame_t)t;
    p[0] = 0xE9; Put32(p + 1, (uint32_t)((uint8_t*)h_BinkDoFrame - (p + 5))); p[5] = 0x90;
    VirtualProtect(p, 6, old, &old);
    FlushInstructionCache(GetCurrentProcess(), p, 6);
    return true;
}

// ------------------------------------------------------------ X3DAudio proxy
static FARPROC Real(const char* name) {
    static HMODULE m = nullptr;
    if (!m) {
        char p[MAX_PATH];
        UINT n = GetSystemDirectoryA(p, MAX_PATH);
        if (n && n < MAX_PATH - 20) { strcat_s(p, "\\X3DAudio1_6.dll"); m = LoadLibraryA(p); }
        if (!m) {
            MessageBoxA(nullptr, "X3DAudio1_6.dll is missing from Windows.\nInstall the DirectX End-User Runtime (June 2010).",
                        "SWTFU_CN", MB_ICONERROR);
            ExitProcess(1);
        }
    }
    return GetProcAddress(m, name);
}
extern "C" {
FARPROC __cdecl ResolveCalculate() { static FARPROC f = Real("X3DAudioCalculate"); return f; }
FARPROC __cdecl ResolveInitialize() { static FARPROC f = Real("X3DAudioInitialize"); return f; }
__declspec(naked) void Proxy_X3DAudioCalculate() { __asm { call ResolveCalculate } __asm { jmp eax } }
__declspec(naked) void Proxy_X3DAudioInitialize() { __asm { call ResolveInitialize } __asm { jmp eax } }
}

BOOL WINAPI DllMain(HINSTANCE self, DWORD why, LPVOID) {
    if (why == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(self);
        GetModuleFileNameA(self, g_dir, MAX_PATH);
        if (char* s = strrchr(g_dir, '\\')) s[1] = 0;
        HMODULE k = GetModuleHandleA("kernel32.dll");
        o_CreateFileA = (CreateFileA_t)GetProcAddress(k, "CreateFileA");
        o_ReadFile = (ReadFile_t)GetProcAddress(k, "ReadFile");
        o_ReadFileEx = (ReadFileEx_t)GetProcAddress(k, "ReadFileEx");
        o_CloseHandle = (CloseHandle_t)GetProcAddress(k, "CloseHandle");
        int n = PatchKernel(k), a = 0, b = 0;
        if (!n) {
            a = PatchImports(GetModuleHandleA(nullptr));
            b = PatchImports(GetModuleHandleA("ScumLibLEC_Retail.dll"));
        }
        bool movie = PatchBink();
        Log("SWTFU_CN 5 loaded; hooks: kernel32 %d, game %d, ScumLib %d, movie %d", n, a, b, movie);
    } else if (why == DLL_PROCESS_DETACH) {
        for (auto& s : g_slots) if (s.at) SetSlot(s.at, s.old);
    }
    return TRUE;
}
