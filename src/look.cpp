// The family's premium look, value for value from Refill 2.0's Theme.cs and Surface.cs, so Juice matches the
// apps it sits beside. Light and OLED come along so "Apply to all apps" in Minibar lands the same in Juice.
#include "look.h"

#include <algorithm>
#include <cmath>
#include <cwctype>
#include <map>
#include <memory>
#include <thread>
#include <vector>

using namespace gfx;

ThemeMode ParseTheme(const wchar_t* s) {
    if (!s) return ThemeMode::Dark;
    std::wstring v(s);
    while (!v.empty() && (v.back() == L' ' || v.back() == L'\t' || v.back() == L'\r' || v.back() == L'\n')) v.pop_back();
    size_t start = v.find_first_not_of(L" \t");
    v = start == std::wstring::npos ? L"" : v.substr(start);
    for (auto& c : v) c = (wchar_t)towlower(c);
    if (v == L"oled") return ThemeMode::Oled;
    if (v == L"light") return ThemeMode::Light;
    return ThemeMode::Dark;   // empty, unknown or hand-edited junk: the default
}

const wchar_t* ThemeName(ThemeMode m) {
    return m == ThemeMode::Oled ? L"oled" : m == ThemeMode::Light ? L"light" : L"dark";
}

const std::vector<AccentPreset>& AccentPresets() {
    static const std::vector<AccentPreset> v = {
        { L"Juice green", kJuiceGreen },
        { L"Mint", Argb(255, 0x3D, 0xDB, 0xB0) },
        { L"Blue", Argb(255, 0x4C, 0xA8, 0xFF) },
        { L"Ube", Argb(255, 0xB0, 0x7C, 0xFF) },
        { L"Fizz pink", Argb(255, 0xFF, 0x5C, 0x9E) },
        { L"Cherry", Argb(255, 0xF2, 0x5F, 0x5C) },
        { L"Tangerine", Argb(255, 0xFF, 0x8A, 0x3D) },
        { L"Honey", Argb(255, 0xF2, 0xC1, 0x4E) },
        { L"Cocoa", Argb(255, 0xD9, 0x9A, 0x62) },
        { L"Silver", Argb(255, 0xC8, 0xC8, 0xC8) },
    };
    return v;
}

bool ParseAccent(const std::wstring& raw, ARGB& out) {
    std::wstring s;
    for (wchar_t c : raw)
        if (c != L' ' && c != L'\t' && c != L'\r' && c != L'\n') s += c;
    if (!s.empty() && s[0] == L'#') s.erase(0, 1);
    if (s.size() != 6) return false;
    unsigned v = 0;
    for (wchar_t c : s) {
        int d = c >= L'0' && c <= L'9' ? c - L'0' : c >= L'a' && c <= L'f' ? c - L'a' + 10 : c >= L'A' && c <= L'F' ? c - L'A' + 10 : -1;
        if (d < 0) return false;
        v = v * 16 + (unsigned)d;
    }
    out = 0xFF000000u | v;
    return true;
}

std::wstring AccentHex(ARGB c) {
    static const wchar_t* hex = L"0123456789ABCDEF";
    std::wstring s = L"#";
    for (int v : { R(c), G(c), B(c) }) {
        s += hex[v >> 4];
        s += hex[v & 15];
    }
    return s;
}

const std::vector<int>& ZoomSteps() {
    static const std::vector<int> v = { 80, 90, 100, 110, 125, 150 };
    return v;
}

int ParseZoom(const std::wstring& s) {
    wchar_t* end = nullptr;
    long v = wcstol(s.c_str(), &end, 10);
    if (end == s.c_str()) return 100;
    while (*end == L' ' || *end == L'%') end++;
    if (*end) return 100;
    int best = 100;
    long bestD = 1000000;
    for (int z : ZoomSteps())
        if (std::labs(z - v) < bestD) {
            bestD = std::labs(z - v);
            best = z;
        }
    return v < 50 || v > 300 ? 100 : best;
}

// ---- colour helpers ----
namespace {
ARGB W(int a) { return Argb(a, 255, 255, 255); }
ARGB K(int a) { return Argb(a, 0, 0, 0); }
ARGB Rgb(unsigned v) { return 0xFF000000u | v; }

void ToHsl(ARGB c, float& h, float& s, float& l) {
    float r = R(c) / 255.f, g = G(c) / 255.f, b = B(c) / 255.f;
    float mx = std::max(r, std::max(g, b)), mn = std::min(r, std::min(g, b));
    l = (mx + mn) / 2;
    float d = mx - mn;
    if (d < 1e-6f) {
        h = s = 0;
        return;
    }
    s = l > 0.5f ? d / (2 - mx - mn) : d / (mx + mn);
    if (mx == r) h = std::fmod((g - b) / d + 6.f, 6.f);
    else if (mx == g) h = (b - r) / d + 2;
    else h = (r - g) / d + 4;
    h *= 60;
}

ARGB FromHsl(float h, float s, float l) {
    float c = (1 - std::fabs(2 * l - 1)) * s, x = c * (1 - std::fabs(std::fmod(h / 60.f, 2.f) - 1)), m = l - c / 2;
    float r, g, b;
    if (h < 60) r = c, g = x, b = 0;
    else if (h < 120) r = x, g = c, b = 0;
    else if (h < 180) r = 0, g = c, b = x;
    else if (h < 240) r = 0, g = x, b = c;
    else if (h < 300) r = x, g = 0, b = c;
    else r = c, g = 0, b = x;
    auto q = [](float v) { return (int)std::lround(std::max(0.f, std::min(1.f, v)) * 255); };
    return Argb(255, q(r + m), q(g + m), q(b + m));
}

float Lum(ARGB c) {
    auto ch = [](int v) {
        float f = v / 255.f;
        return f <= 0.03928f ? f / 12.92f : std::pow((f + 0.055f) / 1.055f, 2.4f);
    };
    return 0.2126f * ch(R(c)) + 0.7152f * ch(G(c)) + 0.0722f * ch(B(c));
}
}  // namespace

ARGB Partner(ARGB accent) {
    float h, s, l;
    ToHsl(accent, h, s, l);
    // GDI+'s GetSaturation/GetBrightness are HSL too, so this is Refill's formula exactly.
    if (s < 0.12f) return Argb(255, 150, 140, 200);   // silver: a cool lilac
    return FromHsl(std::fmod(h + 310.f, 360.f), std::min(1.f, s * 0.9f), std::max(0.45f, std::min(0.62f, l)));
}

float Contrast(ARGB a, ARGB b) {
    float la = Lum(a), lb = Lum(b);
    if (la < lb) std::swap(la, lb);
    return (la + 0.05f) / (lb + 0.05f);
}

Look MakeLook(ThemeMode mode, ARGB accent) {
    Look L;
    L.mode = mode;
    accent |= 0xFF000000u;
    if (mode == ThemeMode::Light) {
        L.light = true;
        L.canvasTop = Rgb(0xF8F7FC), L.canvasBottom = Rgb(0xE9E7F0);
        L.glowA = 62, L.glowB = 40, L.grain = 4;
        L.edgeTop = W(255), L.edgeBottom = K(26);
        L.card = W(208), L.cardSoft = W(150), L.cardHi = W(240), L.cardHover = W(170);
        L.btn = K(11), L.btnHover = K(20);
        L.field = Rgb(0xFFFFFF), L.border = K(30), L.hairline = K(22);
        L.text = Rgb(0x18181D), L.sub = Rgb(0x4A4954), L.dim = Rgb(0x5A5964), L.track = K(34);
        L.red = Rgb(0xB3261E);
        L.menuBack = Rgb(0xFFFFFF), L.menuHi = Rgb(0xEFEEF4), L.menuSep = Rgb(0xE3E2E9), L.menuEdge = Rgb(0xDAD9E1);
        L.low = Rgb(0xC42B1C), L.warn = Rgb(0xB36B00), L.charge = Rgb(0x0F7B0F), L.stale = Rgb(0x8A8A8A);
    } else if (mode == ThemeMode::Oled) {
        L.canvasTop = Rgb(0x000000), L.canvasBottom = Rgb(0x000000);
        L.glowA = 26, L.glowB = 16, L.grain = 3;
        L.edgeTop = W(30), L.edgeBottom = W(9);
        L.card = W(10), L.cardSoft = W(6), L.cardHi = W(16), L.cardHover = W(20);
        L.btn = W(14), L.btnHover = W(26);
        L.field = Rgb(0x0B0B0E), L.border = W(32), L.hairline = W(22);
        L.text = Argb(255, 242, 242, 242), L.sub = Argb(255, 178, 178, 178), L.dim = Argb(255, 150, 150, 150), L.track = W(26);
        L.red = Argb(255, 255, 112, 112);
        L.menuBack = Rgb(0x0E0E12), L.menuHi = Rgb(0x1D1D23), L.menuSep = Rgb(0x24242B), L.menuEdge = Rgb(0x2A2A31);
        L.low = Rgb(0xFF635A), L.warn = Rgb(0xFFC13B), L.charge = Rgb(0x6CD86C), L.stale = Rgb(0x8C8C8C);
    } else {
        L.canvasTop = Rgb(0x1E1C27), L.canvasBottom = Rgb(0x0E0D13);
        L.glowA = 44, L.glowB = 30, L.grain = 5;
        L.edgeTop = W(34), L.edgeBottom = W(7);
        L.card = W(13), L.cardSoft = W(7), L.cardHi = W(21), L.cardHover = W(23);
        L.btn = W(17), L.btnHover = W(28);
        L.field = Rgb(0x121118), L.border = W(30), L.hairline = W(17);
        L.text = Rgb(0xF5F4F8), L.sub = Rgb(0xC6C4D0), L.dim = Rgb(0xBAB8C4), L.track = W(24);
        L.red = Argb(255, 255, 160, 156);
        L.menuBack = Rgb(0x1F1E27), L.menuHi = Rgb(0x2D2C36), L.menuSep = Rgb(0x302F3A), L.menuEdge = Rgb(0x383743);
        L.low = Rgb(0xFF635A), L.warn = Rgb(0xFFC13B), L.charge = Rgb(0x6CD86C), L.stale = Rgb(0x8C8C8C);
    }
    L.accent = accent;
    L.partner = Partner(accent);
    L.accentText = L.light ? Mix(accent, Argb(255, 0, 0, 0), 0.45f) : accent;
    L.ink = Argb(255, 24, 24, 24);
    return L;
}

// ---- the page picture ----
namespace {
// how bright a glow is at distance d (0 = middle, 1 = edge): Refill's blend, an ease with no visible rim
float GlowAt(float d) {
    static const float pos[] = { 0.f, 0.2f, 0.45f, 0.7f, 0.9f, 1.f };   // from the edge (0) to the middle (1)
    static const float fac[] = { 0.f, 0.08f, 0.3f, 0.62f, 0.88f, 1.f };
    float p = 1 - d;
    if (p <= 0) return 0;
    for (int i = 1; i < 6; i++)
        if (p <= pos[i]) {
            float t = (p - pos[i - 1]) / (pos[i] - pos[i - 1]);
            return fac[i - 1] + (fac[i] - fac[i - 1]) * t;
        }
    return 1;
}

uint32_t Hash(uint32_t x) {
    x ^= x >> 16;
    x *= 0x7feb352dU;
    x ^= x >> 15;
    x *= 0x846ca68bU;
    x ^= x >> 16;
    return x;
}
}  // namespace

namespace {
struct GlowSpec {
    float cx, cy, rx, ry;
    int a;
    ARGB c;
};

// Rows y0..y1 of the page picture. Pixel for pixel the same sums as always; only work that can't change a
// pixel is skipped (a glow is looked at only across the span of the row it can reach) and the grain's
// specks come from a table instead of a hash per pixel. Opening Settings, resizing it and every theme or
// accent change build this picture, and a full-size page at 150% took tens of milliseconds before.
void CanvasRows(Image& img, const Look& L, const GlowSpec* glows, const int* grainTab, int y0, int y1) {
    const int w = img.w, h = img.h;
    for (int y = y0; y < y1; y++) {
        float t = h > 1 ? (y + 0.5f) / h : 0;
        float r = (float)R(L.canvasTop) + (R(L.canvasBottom) - R(L.canvasTop)) * t;
        float gg = (float)G(L.canvasTop) + (G(L.canvasBottom) - G(L.canvasTop)) * t;
        float b = (float)B(L.canvasTop) + (B(L.canvasBottom) - B(L.canvasTop)) * t;
        int xa[2] = { 0, 0 }, xb[2] = { 0, 0 };   // the columns each glow can touch on this row
        for (int i = 0; i < 2; i++) {
            const GlowSpec& s = glows[i];
            if (s.a <= 0) continue;
            float dy = (y + 0.5f - s.cy) / s.ry;
            if (dy * dy >= 1) continue;
            float half = s.rx * std::sqrt(1 - dy * dy);
            xa[i] = std::max(0, (int)std::floor(s.cx - half - 0.5f) - 1);
            xb[i] = std::min(w, (int)std::ceil(s.cx + half - 0.5f) + 2);
        }
        const int* grainRow = grainTab ? grainTab + (y % 96) * 96 : nullptr;
        uint32_t* row = (uint32_t*)((uint8_t*)img.px + (size_t)y * img.stride);
        for (int x = 0; x < w; x++) {
            float pr = r, pg = gg, pb = b;
            for (int i = 0; i < 2; i++) {
                if (x < xa[i] || x >= xb[i]) continue;
                const GlowSpec& s = glows[i];
                float dx = (x + 0.5f - s.cx) / s.rx, dy = (y + 0.5f - s.cy) / s.ry;
                float d = std::sqrt(dx * dx + dy * dy);
                if (d >= 1) continue;
                float a = s.a / 255.f * GlowAt(d);
                pr += (R(s.c) - pr) * a;
                pg += (G(s.c) - pg) * a;
                pb += (B(s.c) - pb) * a;
            }
            if (grainRow) {
                // the same specks every time (keyed on the pixel), so nothing shimmers while redrawing
                int v = grainRow[x % 96];
                float a = std::abs(v) / 255.f, target = v >= 0 ? 255.f : 0.f;
                pr += (target - pr) * a;
                pg += (target - pg) * a;
                pb += (target - pb) * a;
            }
            auto q = [](float v) { return (uint32_t)std::lround(std::max(0.f, std::min(255.f, v))); };
            row[x] = 0xFF000000u | (q(pr) << 16) | (q(pg) << 8) | q(pb);
        }
    }
}
}  // namespace

void PaintCanvas(Image& img, const Look& L) {
    const int w = img.w, h = img.h;
    const float big = (float)std::max(w, h);
    GlowSpec glows[2] = {
        { w * 0.86f, -h * 0.10f, big * 0.62f, big * 0.46f, L.glowA, L.accent },
        { w * 0.04f, h * 1.06f, big * 0.52f, big * 0.38f, L.glowB, L.partner },
    };
    std::vector<int> grain;
    if (L.grain > 0) {
        grain.resize(96 * 96);
        for (int y = 0; y < 96; y++)
            for (int x = 0; x < 96; x++)
                grain[y * 96 + x] = (int)(Hash((uint32_t)x * 7919u + (uint32_t)y * 104729u + 1407u) % (uint32_t)(2 * L.grain + 1)) - L.grain;
    }
    const int* gt = grain.empty() ? nullptr : grain.data();
    // A big picture is split across a few threads (each row is independent).
    int parts = 1;
    if ((long long)w * h >= 250000) parts = (int)std::max(1u, std::min(4u, std::thread::hardware_concurrency()));
    if (parts <= 1) {
        CanvasRows(img, L, glows, gt, 0, h);
        return;
    }
    std::vector<std::thread> pool;
    int step = (h + parts - 1) / parts;
    try {
        for (int i = 1; i < parts; i++) {
            int a = i * step, b = std::min(h, a + step);
            if (a < b) pool.emplace_back(CanvasRows, std::ref(img), std::cref(L), glows, gt, a, b);
        }
    } catch (...) {
        // no thread: the rows it would have drawn are drawn here instead
        for (auto& t : pool) t.join();
        CanvasRows(img, L, glows, gt, step, h);
        CanvasRows(img, L, glows, gt, 0, std::min(h, step));
        return;
    }
    CanvasRows(img, L, glows, gt, 0, std::min(h, step));
    for (auto& t : pool) t.join();
}

Image& CachedCanvas(int w, int h, const Look& L) {
    struct Slot {
        int w, h, mode;
        ARGB accent;
        std::unique_ptr<Image> img;
    };
    static std::vector<Slot> cache;
    for (auto& c : cache)
        if (c.w == w && c.h == h && c.mode == (int)L.mode && c.accent == L.accent) return *c.img;
    if (cache.size() >= 8) cache.erase(cache.begin());
    Slot s{ w, h, (int)L.mode, L.accent, std::unique_ptr<Image>(new Image(w, h)) };
    PaintCanvas(*s.img, L);
    cache.push_back(std::move(s));
    return *cache.back().img;
}

void PaintGlass(Paint& g, const RectF& r, float radius, const Look& L, float hover, bool hi) {
    ARGB fill = hi ? L.cardHi : L.card;
    if (hover > 0) fill = Mix(fill, L.cardHover, std::min(1.f, hover));
    if (L.light) {
        // light glass: a whisper of shadow under the card so it lifts off the pale page
        g.Fill({ r.x, r.y + 1.5f, r.w, r.h }, radius, K(10));
    }
    // Dark glass fades by only 4 steps of alpha from top to bottom. Windows' gradient brush rounds the alpha
    // and the colour of such a faint gradient at different rows, so the card came out in stripes (light
    // and dark bands every few dozen pixels). A gradient that small can't be seen anyway: one even fill at
    // its middle value looks the same and is perfectly smooth. Light glass fades by 40 steps, which stays.
    int fade = L.light ? 40 : 4;
    if (fade <= 8) g.Fill(r, radius, WithAlpha(fill, std::max(0, A(fill) - fade / 2)));
    else g.FillV(r, radius, fill, WithAlpha(fill, std::max(0, A(fill) - fade)));
    g.StrokeV(r.Inset(0.5f), std::max(0.f, radius - 0.5f), L.edgeTop, L.edgeBottom, 1.f);
}

void PaintHalo(Paint& g, const RectF& r, float radius, ARGB c, float spread, int alpha) {
    const int steps = 4;
    for (int i = steps; i >= 1; i--) {
        float d = spread * i / steps;
        int a = alpha * (steps - i + 1) / (steps * 3);
        g.Fill({ r.x - d, r.y - d, r.w + 2 * d, r.h + 2 * d }, radius + d, WithAlpha(c, a));
    }
}

void PaintBar(Paint& g, const RectF& r, float fraction, ARGB a, ARGB b, const Look& L, bool glossy) {
    float rad = r.h / 2;
    g.Fill(r, rad, L.track);
    fraction = std::max(0.f, std::min(1.f, fraction));
    if (fraction <= 0) return;
    RectF f{ r.x, r.y, std::max(r.h, r.w * fraction), r.h };
    if (!L.light && glossy) PaintHalo(g, f, rad, a, r.h * 0.45f, 70);
    g.FillH(f, rad, b, a);
    if (glossy && r.h >= 5) {
        // a thin highlight along the top: the "juicy" sheen
        RectF s{ f.x + rad * 0.6f, f.y + r.h * 0.16f, std::max(0.f, f.w - rad * 1.2f), std::max(1.f, r.h * 0.22f) };
        if (s.w > 1) g.Fill(s, s.h / 2, W(L.light ? 70 : 60));
    }
}

void PaintToggle(Paint& g, const RectF& r, float t, float hover, const Look& L) {
    t = std::max(0.f, std::min(1.f, t));
    float rad = r.h / 2;
    ARGB off = L.light ? K(26) : W(30);
    if (hover > 0) off = Mix(off, L.light ? K(40) : W(44), hover);
    g.Fill(r, rad, off);
    if (t > 0) {
        ARGB a = WithAlpha(L.accent, (int)(255 * t));
        ARGB b = WithAlpha(Mix(L.accent, L.partner, 0.35f), (int)(255 * t));
        g.FillH(r, rad, b, a);
    }
    g.Stroke(r.Inset(0.5f), rad - 0.5f, L.light ? K(30) : W(22), 1);
    float pad = std::max(2.f, r.h * 0.14f);
    float k = r.h - pad * 2;
    float x = r.x + pad + (r.w - pad * 2 - k) * t;
    RectF knob{ x, r.y + pad, k, k };
    g.FillEllipse({ knob.x, knob.y + 1, knob.w, knob.h }, K(L.light ? 40 : 60));
    g.FillEllipse(knob, t > 0.5f || L.light ? Argb(255, 255, 255, 255) : Argb(255, 228, 226, 234));
}

void PaintRing(Paint& g, const RectF& r, float radius, const Look& L, float scale) {
    float d = 2.5f * scale;
    g.Stroke({ r.x - d, r.y - d, r.w + 2 * d, r.h + 2 * d }, radius + d, L.light ? L.accentText : L.accent, 2.f * scale);
}

ARGB HsvToRgb(float h, float s, float v) {
    h = std::fmod(std::fmod(h, 360.f) + 360.f, 360.f);
    s = std::max(0.f, std::min(1.f, s));
    v = std::max(0.f, std::min(1.f, v));
    float c = v * s, x = c * (1 - std::fabs(std::fmod(h / 60.f, 2.f) - 1)), m = v - c;
    float r = 0, g = 0, b = 0;
    int k = (int)(h / 60) % 6;
    switch (k) {
        case 0: r = c, g = x; break;
        case 1: r = x, g = c; break;
        case 2: g = c, b = x; break;
        case 3: g = x, b = c; break;
        case 4: r = x, b = c; break;
        default: r = c, b = x; break;
    }
    auto q = [&](float f) { return (int)std::lround((f + m) * 255); };
    return Argb(255, q(r), q(g), q(b));
}

void RgbToHsv(ARGB c, float& h, float& s, float& v) {
    float r = R(c) / 255.f, g = G(c) / 255.f, b = B(c) / 255.f;
    float mx = std::max(r, std::max(g, b)), mn = std::min(r, std::min(g, b)), d = mx - mn;
    v = mx;
    s = mx > 0 ? d / mx : 0;
    if (d <= 0) h = 0;
    else if (mx == r) h = 60 * std::fmod((g - b) / d, 6.f);
    else if (mx == g) h = 60 * ((b - r) / d + 2);
    else h = 60 * ((r - g) / d + 4);
    if (h < 0) h += 360;
}

int PresetIndex(ARGB c) {
    const auto& p = AccentPresets();
    for (size_t i = 0; i < p.size(); i++)
        if ((p[i].color | 0xFF000000u) == (c | 0xFF000000u)) return (int)i;
    return -1;
}
