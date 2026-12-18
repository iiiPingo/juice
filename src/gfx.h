// gfx: a small drawing layer over the GDI+ flat API. The same code runs on Windows (gdiplus.dll) and, for
// the render checks in tests/, on Linux (libgdiplus), so what the renders show is what Juice draws.
// No windows.h here: the widget, Settings window and glyph code include this header on both systems.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace gfx {

using ARGB = uint32_t;
constexpr ARGB Argb(int a, int r, int g, int b) {
    return ((ARGB)(a & 255) << 24) | ((ARGB)(r & 255) << 16) | ((ARGB)(g & 255) << 8) | (ARGB)(b & 255);
}
constexpr int A(ARGB c) { return (c >> 24) & 255; }
constexpr int R(ARGB c) { return (c >> 16) & 255; }
constexpr int G(ARGB c) { return (c >> 8) & 255; }
constexpr int B(ARGB c) { return c & 255; }
inline ARGB WithAlpha(ARGB c, int a) { return (c & 0x00FFFFFFu) | ((ARGB)(a < 0 ? 0 : a > 255 ? 255 : a) << 24); }
ARGB Mix(ARGB a, ARGB b, float t);   // straight blend of every channel, t 0..1
ARGB Over(ARGB under, ARGB over);    // a see-through colour laid over a solid one (result opaque)

struct RectF {
    float x = 0, y = 0, w = 0, h = 0;
    float R() const { return x + w; }
    float B() const { return y + h; }
    float CX() const { return x + w / 2; }
    float CY() const { return y + h / 2; }
    bool Has(float px, float py) const { return px >= x && py >= y && px < x + w && py < y + h; }
    RectF Inset(float d) const { return { x + d, y + d, w - 2 * d, h - 2 * d }; }
    RectF Inset(float dx, float dy) const { return { x + dx, y + dy, w - 2 * dx, h - 2 * dy }; }
};
struct SizeF { float w = 0, h = 0; };
struct PointF { float x = 0, y = 0; };

bool Startup();
void Shutdown();

// Fonts: Lexend (Medium and Bold, built into Juice.exe) when loaded, else Segoe UI Variable / Segoe UI / DejaVu.
bool AddFontMemory(const void* data, int size, bool bold);   // bold = Lexend-Bold, else Lexend-Medium
bool AddFontFile(const std::wstring& path, bool bold);
bool HaveLexend();

class Font {
public:
    Font(bool bold, float px);   // px = em height in pixels
    ~Font();
    Font(const Font&) = delete;
    Font& operator=(const Font&) = delete;
    void* h = nullptr;
    float px;
    bool bold;
    // Distance from the top of a line to the middle of a capital letter, in pixels. Read once per face by
    // drawing an "H" (Windows GDI+ and libgdiplus place the baseline differently, and Lexend's tall Windows
    // line box puts GDI+'s own vertical centring about 6% of an em too low), so centred text is centred by eye.
    float capMid = 0;
};

// A 32-bit picture in premultiplied BGRA (the layout of a Windows DIB section). Either owns its pixels
// or draws straight into memory it is given (the widget's DIB).
class Image {
public:
    Image(int w, int h);
    Image(int w, int h, void* pixels, int stride);   // borrowed memory
    ~Image();
    Image(const Image&) = delete;
    Image& operator=(const Image&) = delete;
    int w, h, stride;
    uint32_t* px;     // row-major, stride in bytes
    void* bmp = nullptr;
    uint32_t& At(int x, int y) { return *(uint32_t*)((uint8_t*)px + (size_t)y * stride + (size_t)x * 4); }
    uint8_t Alpha(int x, int y) { return (uint8_t)(At(x, y) >> 24); }

private:
    std::vector<uint32_t> own_;
};

class Path {
public:
    explicit Path(bool winding = true);
    ~Path();
    Path(const Path&) = delete;
    Path& operator=(const Path&) = delete;
    void Round(const RectF& r, float rad);
    void Ellipse(const RectF& r);
    void Rect(const RectF& r);
    void Line(float x1, float y1, float x2, float y2);
    void Bezier(float x1, float y1, float x2, float y2, float x3, float y3, float x4, float y4);
    void Arc(const RectF& r, float start, float sweep);
    void Polygon(const PointF* pts, int n);
    void Start();
    void Close();
    void* h = nullptr;
};

enum class Align { Left, Center, Right };

struct TextOpts {
    Align align = Align::Left;
    bool vcenter = true;
    bool ellipsis = true;   // one line, cut with "..." when too long
    bool wrap = false;      // several lines inside the rectangle's width (ellipsis ignored)
};

class Paint {
public:
    explicit Paint(Image& img, bool clearType = false);
    ~Paint();
    Paint(const Paint&) = delete;
    Paint& operator=(const Paint&) = delete;

    void Clear(ARGB c);
    void FillRect(const RectF& r, ARGB c);
    void Fill(const RectF& r, float rad, ARGB c);                      // rounded rectangle
    void FillV(const RectF& r, float rad, ARGB top, ARGB bottom);      // rounded, top to bottom gradient
    void FillH(const RectF& r, float rad, ARGB left, ARGB right);      // rounded, left to right gradient
    void Stroke(const RectF& r, float rad, ARGB c, float width);
    void StrokeV(const RectF& r, float rad, ARGB top, ARGB bottom, float width);   // lit edge
    void FillPath(Path& p, ARGB c);
    void FillPathV(Path& p, const RectF& box, ARGB top, ARGB bottom);
    void StrokePath(Path& p, ARGB c, float width, bool roundCaps = false);
    void FillEllipse(const RectF& r, ARGB c);
    void StrokeEllipse(const RectF& r, ARGB c, float width);
    void Arc(const RectF& r, float start, float sweep, ARGB c, float width, bool roundCaps);
    void Line(float x1, float y1, float x2, float y2, ARGB c, float width, bool roundCaps = true);
    void Bezier(float x1, float y1, float x2, float y2, float x3, float y3, float x4, float y4, ARGB c, float width, bool roundCaps);
    void Text(const std::wstring& s, Font& f, const RectF& r, ARGB c, const TextOpts& o = {});
    void Image_(Image& img, const RectF& r);
    void Copy(Image& img, float x, float y);   // 1:1, pixel for pixel (rounded to whole pixels)
    void Translate(float dx, float dy);
    // Only the part of the picture inside `dev` (device pixels, before any Translate) can change: GDI+ is clipped to it
    // and everything that falls wholly outside is never built. Call it first, before Translate.
    void Limit(const RectF& dev);
    void Save();                                    // keeps the clip and transform until Restore()
    void Restore();
    void ScaleAbout(float cx, float cy, float k);   // a Save() that also scales about a point
    void ClipRoundKeep(const RectF& r, float rad) { ClipRound(r, rad); }
    void ClipRound(const RectF& r, float rad);
    void ClipRect(const RectF& r);
    void NoClip();
    void* h = nullptr;
    int hint = 4;   // text rendering hint in use (4 anti-alias, 5 ClearType)

private:
    // Drawing that lands wholly outside the picture is skipped: the Settings page is taller than its window,
    // and building GDI+ paths, brushes and text for the cards scrolled out of sight was wasted work every frame.
    bool Off(const RectF& r, float margin) const {
        float x = r.x + tx_, y = r.y + ty_;
        return x - margin >= vw_ || y - margin >= vh_ || x + r.w + margin <= vx_ || y + r.h + margin <= vy_;
    }
    float tx_ = 0, ty_ = 0, vx_ = 0, vy_ = 0, vw_ = 0, vh_ = 0;
    bool limited_ = false;
    struct State {
        unsigned id;
        float tx, ty;
    };
    std::vector<State> stack_;
};

// Text size on one line (maxW <= 0) or wrapped to maxW.
SizeF Measure(const std::wstring& s, Font& f, float maxW = 0);
// s, or its longest start that fits maxW with "..." added.
std::wstring Fit(const std::wstring& s, Font& f, float maxW);

}  // namespace gfx
