// Juice's look is DrinkUIKit's: the palette comes from drinkkit.h value for value (the C# kit and the header are
// compared by native\check.cmd), the corner light is the kit's CornerLight, and the eleven accent swatches are the kit's.
#include "look.h"

#include <algorithm>
#include <cmath>
#include <cwctype>

using namespace gfx;

ThemeMode ParseTheme(const wchar_t* s) {
    if (!s) return ThemeMode::Oled;
    std::wstring v(s);
    size_t start = v.find_first_not_of(L" \t\r\n");
    v = start == std::wstring::npos ? L"" : v.substr(start);
    while (!v.empty() && (v.back() == L' ' || v.back() == L'\t' || v.back() == L'\r' || v.back() == L'\n')) v.pop_back();
    for (auto& c : v) c = (wchar_t)towlower(c);
    if (v == L"dark" || v == L"light") return ThemeMode::Dark;   // Light is gone: Dark is the nearest
    return ThemeMode::Oled;                                      // oled, empty, unknown or hand-edited junk: the default
}

const wchar_t* ThemeName(ThemeMode m) { return m == ThemeMode::Dark ? L"dark" : L"oled"; }

drinkkit::Theme KitTheme(ThemeMode m) { return m == ThemeMode::Dark ? drinkkit::Theme::Dark : drinkkit::Theme::Oled; }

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

const std::vector<ARGB>& AccentSwatches() {
    static const std::vector<ARGB> v = [] {
        std::vector<ARGB> out;
        for (uint32_t c : drinkkit::Swatches) out.push_back(0xFF000000u | c);
        return out;
    }();
    return v;
}

int SwatchIndex(ARGB c) {
    c |= 0xFF000000u;
    const auto& v = AccentSwatches();
    for (size_t i = 0; i < v.size(); i++)
        if (v[i] == c) return (int)i;
    return -1;
}

const std::vector<int>& ZoomSteps() {
    static const std::vector<int> v = { 80, 90, 100, 110, 120, 130, 140, 150, 160, 170, 180, 190, 200 };
    return v;
}

int ParseZoom(const std::wstring& s) {
    wchar_t* end = nullptr;
    long v = wcstol(s.c_str(), &end, 10);
    if (end == s.c_str()) return 100;
    while (*end == L' ' || *end == L'%') end++;
    if (*end) return 100;
    if (v < 50 || v > 300) return 100;
    int best = 100;
    long bestD = 1000000;
    for (int z : ZoomSteps())
        if (std::labs(z - v) < bestD) {
            bestD = std::labs(z - v);
            best = z;
        }
    return best;
}

int ZoomStep(int zoom, int dir) {
    const auto& st = ZoomSteps();
    int i = 2;
    for (size_t k = 0; k < st.size(); k++)
        if (st[k] == zoom) i = (int)k;
    i = std::max(0, std::min((int)st.size() - 1, i + dir));
    return st[i];
}

// ---- the palette ----
namespace {
float Lum(ARGB c) {
    auto ch = [](int v) {
        float f = v / 255.f;
        return f <= 0.03928f ? f / 12.92f : std::pow((f + 0.055f) / 1.055f, 2.4f);
    };
    return 0.2126f * ch(R(c)) + 0.7152f * ch(G(c)) + 0.0722f * ch(B(c));
}
}  // namespace

float Contrast(ARGB a, ARGB b) {
    float la = Lum(a), lb = Lum(b);
    if (la < lb) std::swap(la, lb);
    return (la + 0.05f) / (lb + 0.05f);
}

Look MakeLook(ThemeMode mode, ARGB accent) {
    Look L;
    L.mode = mode;
    accent |= 0xFF000000u;
    drinkkit::Theme t = KitTheme(mode);
    drinkkit::Palette p = drinkkit::For(t);
    L.bg = p.bg, L.nav = p.nav, L.card = p.card, L.inner = p.inner, L.hover = p.hover, L.border = p.border;
    L.text = p.text, L.sub = p.sub, L.dim = p.dim, L.track = p.track, L.red = p.red, L.green = p.green;
    L.raised = p.raised, L.edge = p.edge;
    L.accent = accent;
    L.accentText = drinkkit::AccentText(accent, t);
    L.ink = drinkkit::Ink(accent);
    L.low = p.red;
    L.warn = Argb(255, 0xFF, 0xC1, 0x3B);
    L.charge = p.green;
    L.stale = p.dim;
    L.glow = drinkkit::GlowStrength(t);
    return L;
}

// ---- colour picker maths ----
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

// ---- the corner light ----
void CornerLight::Build(int w, int h, float cx, float cy, float radius, ARGB bg, ARGB tint, float strength) {
    if (w < 1 || h < 1) return;
    static const int bayer[16] = { 0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5 };
    std::wstring wanted = std::to_wstring(w) + L"x" + std::to_wstring(h) + L"/" + std::to_wstring((int)(cx * 10)) + L"/" +
                          std::to_wstring((int)(cy * 10)) + L"/" + std::to_wstring((int)(radius * 10));
    if (wanted != shapeKey_ || !img_) {
        img_.reset(new gfx::Image(w, h));
        shape_.assign((size_t)w * h, 0);
        float r2 = radius * radius;
        size_t i = 0;
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++, i++) {
                float dx = x - cx, dy = y - cy, d2 = dx * dx + dy * dy;
                float t = d2 >= r2 ? 0.f : 1.f - std::sqrt(d2) / radius;
                shape_[i] = (uint16_t)((int)(t * t * 1023 + .5f) * 16 + bayer[(y & 3) * 4 + (x & 3)]);   // dithered, so it never bands
            }
        shapeKey_ = wanted;
        paintKey_.clear();
    }
    std::wstring colour = std::to_wstring(bg) + L"/" + std::to_wstring(tint) + L"/" + std::to_wstring((int)(strength * 500));
    if (colour == paintKey_) return;
    paintKey_ = colour;
    for (int q = 0; q < 1024; q++) {
        float a = strength * q / 1023.f;
        float r = R(bg) + (R(tint) - R(bg)) * a, g = G(bg) + (G(tint) - G(bg)) * a, b = B(bg) + (B(tint) - B(bg)) * a;
        for (int d = 0; d < 16; d++) {
            float n = (d + .5f) / 16.f;
            lut_[q * 16 + d] = 0xFF000000u | (uint32_t)std::min(255, (int)(r + n)) << 16 | (uint32_t)std::min(255, (int)(g + n)) << 8 | (uint32_t)std::min(255, (int)(b + n));
        }
    }
    size_t i = 0;
    for (int y = 0; y < h; y++) {
        uint32_t* row = (uint32_t*)((uint8_t*)img_->px + (size_t)y * img_->stride);
        for (int x = 0; x < w; x++, i++) row[x] = lut_[shape_[i]];
    }
}
