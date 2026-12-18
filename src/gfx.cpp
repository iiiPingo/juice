// gfx: the GDI+ flat API, declared here by hand so the same file builds against gdiplus.dll (Windows) and
// libgdiplus (Linux render checks). Every handle is an opaque pointer; every call's status is ignored on
// purpose: a failed draw leaves a blank spot, never a crash.
#include "gfx.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <unordered_map>

#ifdef _WIN32
#define GDIPAPI __stdcall
#else
#define GDIPAPI
#endif

namespace {
typedef int St;
typedef void* H;
typedef float REAL;
struct GpPointF { REAL X, Y; };
struct GpRectF { REAL X, Y, Width, Height; };
struct StartupInput {
    uint32_t version = 1;
    void* debug = nullptr;
    int noThread = 0;
    int noCodecs = 0;
};
}  // namespace

extern "C" {
St GDIPAPI GdiplusStartup(uintptr_t* token, const StartupInput* input, void* output);
void GDIPAPI GdiplusShutdown(uintptr_t token);
St GDIPAPI GdipCreateBitmapFromScan0(int w, int h, int stride, int format, uint8_t* scan0, H* bmp);
St GDIPAPI GdipGetImageGraphicsContext(H img, H* g);
St GDIPAPI GdipDeleteGraphics(H g);
St GDIPAPI GdipDisposeImage(H img);
St GDIPAPI GdipGraphicsClear(H g, gfx::ARGB c);
St GDIPAPI GdipSetSmoothingMode(H g, int m);
St GDIPAPI GdipSetPixelOffsetMode(H g, int m);
St GDIPAPI GdipSetTextRenderingHint(H g, int m);
St GDIPAPI GdipSetInterpolationMode(H g, int m);
St GDIPAPI GdipSetCompositingQuality(H g, int m);
St GDIPAPI GdipCreateSolidFill(gfx::ARGB c, H* brush);
St GDIPAPI GdipCreateLineBrush(const GpPointF* p1, const GpPointF* p2, gfx::ARGB c1, gfx::ARGB c2, int wrap, H* brush);
St GDIPAPI GdipDeleteBrush(H brush);
St GDIPAPI GdipCreatePen1(gfx::ARGB c, REAL width, int unit, H* pen);
St GDIPAPI GdipCreatePen2(H brush, REAL width, int unit, H* pen);
St GDIPAPI GdipSetPenStartCap(H pen, int cap);
St GDIPAPI GdipSetPenEndCap(H pen, int cap);
St GDIPAPI GdipSetPenLineJoin(H pen, int join);
St GDIPAPI GdipDeletePen(H pen);
St GDIPAPI GdipCreatePath(int fill, H* path);
St GDIPAPI GdipDeletePath(H path);
St GDIPAPI GdipAddPathArc(H path, REAL x, REAL y, REAL w, REAL h, REAL start, REAL sweep);
St GDIPAPI GdipAddPathLine(H path, REAL x1, REAL y1, REAL x2, REAL y2);
St GDIPAPI GdipAddPathBezier(H path, REAL x1, REAL y1, REAL x2, REAL y2, REAL x3, REAL y3, REAL x4, REAL y4);
St GDIPAPI GdipAddPathEllipse(H path, REAL x, REAL y, REAL w, REAL h);
St GDIPAPI GdipAddPathRectangle(H path, REAL x, REAL y, REAL w, REAL h);
St GDIPAPI GdipAddPathPolygon(H path, const GpPointF* pts, int n);
St GDIPAPI GdipStartPathFigure(H path);
St GDIPAPI GdipClosePathFigure(H path);
St GDIPAPI GdipFillPath(H g, H brush, H path);
St GDIPAPI GdipDrawPath(H g, H pen, H path);
St GDIPAPI GdipFillRectangle(H g, H brush, REAL x, REAL y, REAL w, REAL h);
St GDIPAPI GdipFillEllipse(H g, H brush, REAL x, REAL y, REAL w, REAL h);
St GDIPAPI GdipDrawEllipse(H g, H pen, REAL x, REAL y, REAL w, REAL h);
St GDIPAPI GdipDrawArc(H g, H pen, REAL x, REAL y, REAL w, REAL h, REAL start, REAL sweep);
St GDIPAPI GdipDrawLine(H g, H pen, REAL x1, REAL y1, REAL x2, REAL y2);
St GDIPAPI GdipDrawBezier(H g, H pen, REAL x1, REAL y1, REAL x2, REAL y2, REAL x3, REAL y3, REAL x4, REAL y4);
St GDIPAPI GdipDrawImageRect(H g, H img, REAL x, REAL y, REAL w, REAL h);
St GDIPAPI GdipTranslateWorldTransform(H g, REAL dx, REAL dy, int order);
St GDIPAPI GdipSetClipRect(H g, REAL x, REAL y, REAL w, REAL h, int combine);
St GDIPAPI GdipSetClipPath(H g, H path, int combine);
St GDIPAPI GdipResetClip(H g);
St GDIPAPI GdipSaveGraphics(H g, unsigned* state);
St GDIPAPI GdipRestoreGraphics(H g, unsigned state);
St GDIPAPI GdipScaleWorldTransform(H g, REAL sx, REAL sy, int order);
St GDIPAPI GdipNewPrivateFontCollection(H* coll);
St GDIPAPI GdipPrivateAddMemoryFont(H coll, const void* mem, int len);
St GDIPAPI GdipPrivateAddFontFile(H coll, const char16_t* file);
St GDIPAPI GdipGetFontCollectionFamilyCount(H coll, int* n);
St GDIPAPI GdipGetFontCollectionFamilyList(H coll, int sought, H* families, int* found);
St GDIPAPI GdipCreateFontFamilyFromName(const char16_t* name, H coll, H* family);
St GDIPAPI GdipIsStyleAvailable(H family, int style, int* yes);
St GDIPAPI GdipGetFamilyName(H family, char16_t* name, int language);
St GDIPAPI GdipDeleteFontFamily(H family);
St GDIPAPI GdipCreateFont(H family, REAL em, int style, int unit, H* font);
St GDIPAPI GdipDeleteFont(H font);
St GDIPAPI GdipStringFormatGetGenericTypographic(H* fmt);
St GDIPAPI GdipCloneStringFormat(H fmt, H* out);
St GDIPAPI GdipSetStringFormatAlign(H fmt, int a);
St GDIPAPI GdipSetStringFormatLineAlign(H fmt, int a);
St GDIPAPI GdipSetStringFormatTrimming(H fmt, int t);
St GDIPAPI GdipSetStringFormatFlags(H fmt, int flags);
St GDIPAPI GdipDeleteStringFormat(H fmt);
St GDIPAPI GdipDrawString(H g, const char16_t* s, int len, H font, const GpRectF* layout, H fmt, H brush);
St GDIPAPI GdipMeasureString(H g, const char16_t* s, int len, H font, const GpRectF* layout, H fmt, GpRectF* box, int* fitted, int* lines);
}

namespace gfx {

SizeF MeasureNow(const std::wstring& s, Font& f, float maxW);

namespace {
enum { kPARGB = 0x000E200B };
enum { kUnitPixel = 2, kUnitWorld = 0 };
enum { kCapFlat = 0, kCapRound = 2, kJoinRound = 2 };
enum { kWrapTileFlipXY = 3 };
enum { kNoWrap = 0x1000, kNoClip = 0x4000, kTrailing = 0x0800, kLineLimit = 0x2000 };

uintptr_t g_token = 0;
// One private collection per face, so each holds exactly one family: looking a private family up by name
// crashes libgdiplus, and Windows and fontconfig name the Medium face differently ("Lexend Medium" vs "Lexend").
H g_coll[2] = { nullptr, nullptr };     // [0] Medium, [1] Bold
H g_fam[2] = { nullptr, nullptr };

std::u16string U16(const std::wstring& s) {
#ifdef _WIN32
    return std::u16string((const char16_t*)s.data(), s.size());
#else
    std::u16string o;
    o.reserve(s.size());
    for (wchar_t c : s) {
        uint32_t v = (uint32_t)c;
        if (v >= 0x10000) {
            v -= 0x10000;
            o += (char16_t)(0xD800 + (v >> 10));
            o += (char16_t)(0xDC00 + (v & 0x3FF));
        } else {
            o += (char16_t)v;
        }
    }
    return o;
#endif
}

H Family(const wchar_t* name) {
    H f = nullptr;
    std::u16string n = U16(name);
    if (GdipCreateFontFamilyFromName(n.c_str(), nullptr, &f) != 0) return nullptr;
    return f;
}

void PickFamily(int i) {
    if (!g_coll[i] || g_fam[i]) return;
    int n = 0;
    GdipGetFontCollectionFamilyCount(g_coll[i], &n);
    if (n < 1) return;
    H fams[4] = {};
    int found = 0;
    GdipGetFontCollectionFamilyList(g_coll[i], n < 4 ? n : 4, fams, &found);
    if (found > 0) g_fam[i] = fams[0];
}

// Installed fonts by name. "Lexend Medium" / "Lexend" find Lexend where it is installed (the Linux render
// harness installs it); Juice itself loads Lexend from its own resources into g_fam.
H g_sysMedium = nullptr, g_sysBold = nullptr;
bool g_sysPicked = false;

void PickFallbacks() {
    if (g_sysPicked) return;
    g_sysPicked = true;
    for (const wchar_t* n : { L"Lexend Medium", L"Segoe UI Variable Text", L"Segoe UI", L"DejaVu Sans" })
        if ((g_sysMedium = Family(n))) break;
    for (const wchar_t* n : { L"Lexend", L"Segoe UI Variable Text Semibold", L"Segoe UI Semibold", L"Segoe UI", L"DejaVu Sans" })
        if ((g_sysBold = Family(n))) break;
}

H g_measureG = nullptr;
Image* g_measureImg = nullptr;
H g_fmtBase = nullptr;
// Measured sizes, kept: the Settings page lays itself out on every frame of a hover fade or a scroll, and the
// same few dozen labels were measured again each time (GdipMeasureString was a large share of a frame).
std::unordered_map<std::u16string, SizeF> g_measured;

H Format(const TextOpts& o, bool measure) {
    H f = nullptr;
    if (!g_fmtBase) GdipStringFormatGetGenericTypographic(&g_fmtBase);
    GdipCloneStringFormat(g_fmtBase, &f);
    if (!f) return nullptr;
    GdipSetStringFormatAlign(f, o.align == Align::Center ? 1 : o.align == Align::Right ? 2 : 0);
    GdipSetStringFormatLineAlign(f, o.vcenter ? 1 : 0);
    int flags = kNoClip | kTrailing;
    if (!o.wrap) flags |= kNoWrap;
    else flags |= kLineLimit;
    GdipSetStringFormatFlags(f, flags);
    GdipSetStringFormatTrimming(f, (!o.wrap && o.ellipsis && !measure) ? 3 : 0);
    return f;
}

H Brush(ARGB c) {
    H b = nullptr;
    GdipCreateSolidFill(c, &b);
    return b;
}

H LineBrush(float x1, float y1, float x2, float y2, ARGB c1, ARGB c2) {
    GpPointF a{ x1, y1 }, b{ x2, y2 };
    if (std::fabs(a.X - b.X) < 0.01f && std::fabs(a.Y - b.Y) < 0.01f) b.Y += 1;
    H br = nullptr;
    GdipCreateLineBrush(&a, &b, c1, c2, kWrapTileFlipXY, &br);
    return br;
}

void RoundPath(H p, const RectF& r, float rad) {
    float d = std::min(rad * 2, std::min(r.w, r.h));
    if (d < 1) {
        GdipAddPathRectangle(p, r.x, r.y, r.w, r.h);
        return;
    }
    GdipStartPathFigure(p);
    GdipAddPathArc(p, r.x, r.y, d, d, 180, 90);
    GdipAddPathArc(p, r.R() - d, r.y, d, d, 270, 90);
    GdipAddPathArc(p, r.R() - d, r.B() - d, d, d, 0, 90);
    GdipAddPathArc(p, r.x, r.B() - d, d, d, 90, 90);
    GdipClosePathFigure(p);
}
}  // namespace

ARGB Mix(ARGB a, ARGB b, float t) {
    t = std::max(0.f, std::min(1.f, t));
    auto m = [&](int x, int y) { return (int)std::lround(x + (y - x) * t); };
    return Argb(m(A(a), A(b)), m(R(a), R(b)), m(G(a), G(b)), m(B(a), B(b)));
}

ARGB Over(ARGB under, ARGB over) {
    float a = A(over) / 255.f;
    auto m = [&](int u, int o) { return (int)std::lround(u + (o - u) * a); };
    return Argb(255, m(R(under), R(over)), m(G(under), G(over)), m(B(under), B(over)));
}

bool Startup() {
    if (g_token) return true;
    StartupInput in;
    if (GdiplusStartup(&g_token, &in, nullptr) != 0) {
        g_token = 0;
        return false;
    }
    return true;
}

void Shutdown() {
    if (g_measureG) GdipDeleteGraphics(g_measureG);
    g_measureG = nullptr;
    delete g_measureImg;
    g_measureImg = nullptr;
    if (g_fmtBase) GdipDeleteStringFormat(g_fmtBase);
    g_fmtBase = nullptr;
    for (H* f : { &g_sysMedium, &g_sysBold })
        if (*f) {
            GdipDeleteFontFamily(*f);
            *f = nullptr;
        }
    g_sysPicked = false;
    if (g_token) GdiplusShutdown(g_token);
    g_token = 0;
}

bool AddFontMemory(const void* data, int size, bool bold) {
    if (!data || size <= 0) return false;
    int i = bold ? 1 : 0;
    if (!g_coll[i]) GdipNewPrivateFontCollection(&g_coll[i]);
    if (!g_coll[i]) return false;
    // GDI+ reads the font from this memory for as long as Juice runs, so it gets its own copy that is never freed.
    void* keep = ::operator new((size_t)size);
    memcpy(keep, data, (size_t)size);
    bool ok = GdipPrivateAddMemoryFont(g_coll[i], keep, size) == 0;
    g_measured.clear();
    PickFamily(i);
    return ok;
}

bool AddFontFile(const std::wstring& path, bool bold) {
    int i = bold ? 1 : 0;
    if (!g_coll[i]) GdipNewPrivateFontCollection(&g_coll[i]);
    if (!g_coll[i]) return false;
    std::u16string p = U16(path);
    bool ok = GdipPrivateAddFontFile(g_coll[i], p.c_str()) == 0;
    g_measured.clear();
    PickFamily(i);
    return ok;
}

bool HaveLexend() {
    if (g_fam[0] && g_fam[1]) return true;
    PickFallbacks();
    std::u16string want = u"Lexend";
    for (H f : { g_sysMedium, g_sysBold }) {
        char16_t name[64] = {};
        if (!f || GdipGetFamilyName(f, name, 0) != 0) return false;
        if (std::u16string(name).compare(0, want.size(), want) != 0) return false;
    }
    return true;
}

namespace {
// Where the middle of an "H" falls below the top of a line of this font, in pixels. Probed at the size it is
// used at (small sizes get their baseline nudged to whole pixels by the rasteriser), edges read to a fraction
// of a pixel from how much of the first and last rows the letter covers.
float CapMid(H font, float px) {
    int W = (int)std::ceil(px * 2) + 16, Hh = (int)std::ceil(px * 3) + 8;
    Image img(W, Hh);
    H g = nullptr;
    GdipGetImageGraphicsContext(img.bmp, &g);
    if (!g) return px * 0.62f;
    GdipSetTextRenderingHint(g, 4);
    TextOpts o;
    o.vcenter = false;
    o.ellipsis = false;
    H fmt = Format(o, false);
    H b = nullptr;
    GdipCreateSolidFill(Argb(255, 255, 255, 255), &b);
    GpRectF lr{ 8, 0, (REAL)(W - 8), (REAL)Hh };
    std::u16string u = u"H";
    GdipDrawString(g, u.c_str(), 1, font, &lr, fmt, b);
    GdipDeleteBrush(b);
    GdipDeleteStringFormat(fmt);
    GdipDeleteGraphics(g);
    int first = -1, last = -1;
    int firstA = 0, lastA = 0;
    for (int y = 0; y < img.h; y++) {
        int mx = 0;
        for (int x = 0; x < img.w; x++) mx = std::max(mx, (int)img.Alpha(x, y));
        if (mx > 8) {
            if (first < 0) first = y, firstA = mx;
            last = y, lastA = mx;
        }
    }
    if (first < 0) return px * 0.62f;
    float top = first + 1 - firstA / 255.f, bottom = last + lastA / 255.f;
    return (top + bottom) / 2;
}
}  // namespace

Font::Font(bool b, float size) : px(size), bold(b) {
    PickFallbacks();
    int i = bold ? 1 : 0;
    H fam = g_fam[i] ? g_fam[i] : bold ? g_sysBold : g_sysMedium;
    int style = bold ? 1 : 0;   // the Medium face is its family's Regular style
    if (fam) {
        int ok = 0;
        GdipIsStyleAvailable(fam, style, &ok);
        if (!ok) style = style ? 0 : 1;
        GdipCreateFont(fam, std::max(1.f, size), style, kUnitPixel, &h);
        if (h) capMid = CapMid(h, std::max(1.f, size));
    }
}

Font::~Font() {
    if (h) GdipDeleteFont(h);
}

Image::Image(int w_, int h_) : w(std::max(1, w_)), h(std::max(1, h_)), stride(std::max(1, w_) * 4) {
    own_.assign((size_t)w * h, 0);
    px = own_.data();
    GdipCreateBitmapFromScan0(w, h, stride, kPARGB, (uint8_t*)px, &bmp);
}

Image::Image(int w_, int h_, void* pixels, int stride_) : w(w_), h(h_), stride(stride_), px((uint32_t*)pixels) {
    GdipCreateBitmapFromScan0(w, h, stride, kPARGB, (uint8_t*)px, &bmp);
}

Image::~Image() {
    if (bmp) GdipDisposeImage(bmp);
}

Path::Path(bool winding) { GdipCreatePath(winding ? 1 : 0, &h); }
Path::~Path() {
    if (h) GdipDeletePath(h);
}
void Path::Round(const RectF& r, float rad) { RoundPath(h, r, rad); }
void Path::Ellipse(const RectF& r) {
    GdipStartPathFigure(h);
    GdipAddPathEllipse(h, r.x, r.y, r.w, r.h);
}
void Path::Rect(const RectF& r) {
    GdipStartPathFigure(h);
    GdipAddPathRectangle(h, r.x, r.y, r.w, r.h);
}
void Path::Line(float x1, float y1, float x2, float y2) { GdipAddPathLine(h, x1, y1, x2, y2); }
void Path::Bezier(float x1, float y1, float x2, float y2, float x3, float y3, float x4, float y4) {
    GdipAddPathBezier(h, x1, y1, x2, y2, x3, y3, x4, y4);
}
void Path::Arc(const RectF& r, float start, float sweep) { GdipAddPathArc(h, r.x, r.y, r.w, r.h, start, sweep); }
void Path::Polygon(const PointF* pts, int n) {
    std::vector<GpPointF> v(n);
    for (int i = 0; i < n; i++) v[i] = { pts[i].x, pts[i].y };
    GdipStartPathFigure(h);
    GdipAddPathPolygon(h, v.data(), n);
}
void Path::Start() { GdipStartPathFigure(h); }
void Path::Close() { GdipClosePathFigure(h); }

Paint::Paint(Image& img, bool clearType) : vw_((float)img.w), vh_((float)img.h) {
    GdipGetImageGraphicsContext(img.bmp, &h);
    if (!h) return;
    GdipSetSmoothingMode(h, 4);        // anti-alias
    GdipSetPixelOffsetMode(h, 2);      // high quality (pixel centres at .5)
    GdipSetInterpolationMode(h, 7);    // high quality bicubic
    GdipSetCompositingQuality(h, 2);   // high quality
    hint = clearType ? 5 : 4;
    GdipSetTextRenderingHint(h, hint);   // ClearType on opaque pictures, plain anti-alias on see-through ones
}

Paint::~Paint() {
    if (h) GdipDeleteGraphics(h);
}

void Paint::Clear(ARGB c) { GdipGraphicsClear(h, c); }

void Paint::FillRect(const RectF& r, ARGB c) {
    if (Off(r, 2)) return;
    H b = Brush(c);
    GdipFillRectangle(h, b, r.x, r.y, r.w, r.h);
    GdipDeleteBrush(b);
}

void Paint::Fill(const RectF& r, float rad, ARGB c) {
    if (r.w < 0.5f || r.h < 0.5f || !A(c) || Off(r, 2)) return;
    Path p;
    p.Round(r, rad);
    FillPath(p, c);
}

void Paint::FillV(const RectF& r, float rad, ARGB top, ARGB bottom) {
    if (r.w < 0.5f || r.h < 0.5f || Off(r, 2)) return;
    Path p;
    p.Round(r, rad);
    FillPathV(p, r, top, bottom);
}

void Paint::FillH(const RectF& r, float rad, ARGB left, ARGB right) {
    if (r.w < 0.5f || r.h < 0.5f || Off(r, 2)) return;
    Path p;
    p.Round(r, rad);
    H b = LineBrush(r.x - 0.5f, 0, r.R() + 0.5f, 0, left, right);
    GdipFillPath(h, b, p.h);
    GdipDeleteBrush(b);
}

void Paint::Stroke(const RectF& r, float rad, ARGB c, float width) {
    if (r.w < 1 || r.h < 1 || !A(c) || Off(r, width + 2)) return;
    Path p;
    p.Round(r, rad);
    StrokePath(p, c, width);
}

void Paint::StrokeV(const RectF& r, float rad, ARGB top, ARGB bottom, float width) {
    if (r.w < 1 || r.h < 1 || Off(r, width + 2)) return;
    Path p;
    p.Round(r, rad);
    H b = LineBrush(0, r.y - 1, 0, r.B() + 1, top, bottom);
    H pen = nullptr;
    GdipCreatePen2(b, width, kUnitWorld, &pen);
    GdipDrawPath(h, pen, p.h);
    GdipDeletePen(pen);
    GdipDeleteBrush(b);
}

void Paint::FillPath(Path& p, ARGB c) {
    H b = Brush(c);
    GdipFillPath(h, b, p.h);
    GdipDeleteBrush(b);
}

void Paint::FillPathV(Path& p, const RectF& box, ARGB top, ARGB bottom) {
    H b = LineBrush(0, box.y - 0.5f, 0, box.B() + 0.5f, top, bottom);
    GdipFillPath(h, b, p.h);
    GdipDeleteBrush(b);
}

static H MakePen(ARGB c, float width, bool round) {
    H pen = nullptr;
    GdipCreatePen1(c, width, kUnitWorld, &pen);
    if (pen && round) {
        GdipSetPenStartCap(pen, kCapRound);
        GdipSetPenEndCap(pen, kCapRound);
        GdipSetPenLineJoin(pen, kJoinRound);
    }
    return pen;
}

void Paint::StrokePath(Path& p, ARGB c, float width, bool roundCaps) {
    H pen = MakePen(c, width, roundCaps);
    GdipDrawPath(h, pen, p.h);
    GdipDeletePen(pen);
}

void Paint::FillEllipse(const RectF& r, ARGB c) {
    if (Off(r, 2)) return;
    H b = Brush(c);
    GdipFillEllipse(h, b, r.x, r.y, r.w, r.h);
    GdipDeleteBrush(b);
}

void Paint::StrokeEllipse(const RectF& r, ARGB c, float width) {
    if (Off(r, width + 2)) return;
    H pen = MakePen(c, width, false);
    GdipDrawEllipse(h, pen, r.x, r.y, r.w, r.h);
    GdipDeletePen(pen);
}

void Paint::Arc(const RectF& r, float start, float sweep, ARGB c, float width, bool roundCaps) {
    if (Off(r, width + 2)) return;
    H pen = MakePen(c, width, roundCaps);
    GdipDrawArc(h, pen, r.x, r.y, r.w, r.h, start, sweep);
    GdipDeletePen(pen);
}

void Paint::Line(float x1, float y1, float x2, float y2, ARGB c, float width, bool roundCaps) {
    H pen = MakePen(c, width, roundCaps);
    GdipDrawLine(h, pen, x1, y1, x2, y2);
    GdipDeletePen(pen);
}

void Paint::Bezier(float x1, float y1, float x2, float y2, float x3, float y3, float x4, float y4, ARGB c, float width, bool roundCaps) {
    H pen = MakePen(c, width, roundCaps);
    GdipDrawBezier(h, pen, x1, y1, x2, y2, x3, y3, x4, y4);
    GdipDeletePen(pen);
}


// Where a line's letters really start and end, drawn left-aligned from x = 0 with the same font and
// rendering hint the picture uses. GDI+ centres by advance widths, which include the side bearings
// and, on Windows with grid fitting, hinted widths, so its centring can sit a pixel or two off the
// letters. Measuring the ink on the real renderer keeps centred words in the middle on any system.
namespace {
struct Ink {
    float l = 0, r = 0;
    bool ok = false;
};

Ink InkSpan(const std::wstring& t, const std::u16string& u, Font& f, int hint) {
    static std::unordered_map<std::u16string, Ink> cache;
    std::u16string key = u;
    key += u'\x1f';
    for (char c : std::to_string((int)std::lround(f.px * 100)) + (f.bold ? "b" : "m") + std::to_string(hint)) key += (char16_t)c;
    auto it = cache.find(key);
    if (it != cache.end()) return it->second;
    Ink ink;
    float adv = Measure(t, f).w;
    const int pad = (int)std::ceil(f.px) + 8;
    int W = (int)std::ceil(adv) + pad * 2, Hh = (int)std::ceil(f.px * 3) + 8;
    if (W > 8000) return ink;
    Image img(W, Hh);
    H g = nullptr;
    GdipGetImageGraphicsContext(img.bmp, &g);
    if (g) {
        GdipGraphicsClear(g, Argb(255, 0, 0, 0));   // opaque, so ClearType draws as it does on screen
        GdipSetSmoothingMode(g, 4);
        GdipSetPixelOffsetMode(g, 2);
        GdipSetTextRenderingHint(g, hint);
        TextOpts o;
        o.vcenter = false;
        o.ellipsis = false;
        H fmt = Format(o, false);
        H b = nullptr;
        GdipCreateSolidFill(Argb(255, 255, 255, 255), &b);
        GpRectF lr{ (REAL)pad, 0, (REAL)(W - pad), (REAL)Hh };
        GdipDrawString(g, u.c_str(), (int)u.size(), f.h, &lr, fmt, b);
        GdipDeleteBrush(b);
        GdipDeleteStringFormat(fmt);
        GdipDeleteGraphics(g);
        int first = -1, last = -1, firstA = 0, lastA = 0;
        for (int x = 0; x < img.w; x++) {
            int mx = 0;
            for (int y = 0; y < img.h; y++) {
                uint32_t p = img.At(x, y);
                mx = std::max(mx, (int)std::max({ (p >> 16) & 255u, (p >> 8) & 255u, p & 255u }));
            }
            if (mx > 8) {
                if (first < 0) first = x, firstA = mx;
                last = x, lastA = mx;
            }
        }
        if (first >= 0) {
            ink.l = first + 1 - firstA / 255.f - pad;
            ink.r = last + lastA / 255.f - pad;
            ink.ok = true;
        }
    }
    if (cache.size() > 1024) cache.clear();
    cache[key] = ink;
    return ink;
}
}  // namespace

void Paint::Text(const std::wstring& s, Font& f, const RectF& r, ARGB c, const TextOpts& o) {
    if (s.empty() || !f.h || r.w <= 0 || Off(r, f.px * 2 + 4)) return;
    std::wstring t = s;
    if (!o.wrap && o.ellipsis) t = Fit(s, f, r.w);   // done here, the same on both systems
    std::u16string u = U16(t);
    TextOpts plain = o;
    plain.ellipsis = false;
    bool optical = o.vcenter && !o.wrap && f.capMid > 0;
    if (optical) plain.vcenter = false;   // placed by hand below: the capitals' middle on the box's middle
    Ink ink;
    if (!o.wrap && o.align == Align::Center) ink = InkSpan(t, u, f, hint);
    if (ink.ok) plain.align = Align::Left;   // placed by hand below: the letters' middle on the box's middle
    H fmt = Format(plain, false);
    H b = Brush(c);
    GpRectF lr{ r.x, r.y, r.w, r.h };
    if (optical) {
        lr.Y = std::round(r.CY() - f.capMid);   // whole pixels: the rasteriser may snap the baseline anyway
        lr.Height = std::max(r.h, f.px * 2);
    }
    if (ink.ok) {
        lr.X = std::round(r.CX() - (ink.l + ink.r) / 2);   // whole pixels, as the probe was drawn
        lr.Width = std::max(r.w, ink.r) + f.px * 2;
    } else if (!o.wrap) {
        // one line: let it run past the box rather than vanish when the box is a hair too small
        lr.Width = r.w + f.px;
        if (o.align == Align::Right) lr.X -= f.px;
        else if (o.align == Align::Center) lr.X -= f.px / 2;
    }
    GdipDrawString(h, u.c_str(), (int)u.size(), f.h, &lr, fmt, b);
    GdipDeleteBrush(b);
    GdipDeleteStringFormat(fmt);
}

void Paint::Image_(Image& img, const RectF& r) {
    if (img.bmp && !Off(r, 2)) GdipDrawImageRect(h, img.bmp, r.x, r.y, r.w, r.h);
}

void Paint::Copy(Image& img, float x, float y) {
    if (!img.bmp || Off({ x, y, (float)img.w, (float)img.h }, 2)) return;
    GdipSetInterpolationMode(h, 5);   // nearest neighbour: an exact copy
    GdipDrawImageRect(h, img.bmp, std::round(x), std::round(y), (REAL)img.w, (REAL)img.h);
    GdipSetInterpolationMode(h, 7);
}

void Paint::Translate(float dx, float dy) {
    GdipTranslateWorldTransform(h, dx, dy, 1);
    tx_ += dx;
    ty_ += dy;
}

void Paint::Save() {
    unsigned st = 0;
    GdipSaveGraphics(h, &st);
    stack_.push_back({ st, tx_, ty_ });
}

void Paint::Restore() {
    if (stack_.empty()) return;
    State st = stack_.back();
    stack_.pop_back();
    GdipRestoreGraphics(h, st.id);
    tx_ = st.tx;
    ty_ = st.ty;
}

// Grows or shrinks everything drawn until Restore() about a point (the press that compresses a control).
void Paint::ScaleAbout(float cx, float cy, float k) {
    Save();
    GdipTranslateWorldTransform(h, cx, cy, 0);   // prepend: the point (cx, cy) in the current coordinates stays put
    GdipScaleWorldTransform(h, k, k, 0);
    GdipTranslateWorldTransform(h, -cx, -cy, 0);
}

void Paint::Limit(const RectF& dev) {
    float x0 = std::max(0.f, dev.x), y0 = std::max(0.f, dev.y), x1 = std::min(vw_, dev.R()), y1 = std::min(vh_, dev.B());
    vx_ = x0, vy_ = y0, vw_ = std::max(x0, x1), vh_ = std::max(y0, y1);
    limited_ = true;
    GdipSetClipRect(h, vx_, vy_, vw_ - vx_, vh_ - vy_, 0);
}

void Paint::ClipRound(const RectF& r, float rad) {
    Path p;
    p.Round(r, rad);
    GdipSetClipPath(h, p.h, 1);   // intersect: the Limit box stays in force
}

void Paint::ClipRect(const RectF& r) { GdipSetClipRect(h, r.x, r.y, r.w, r.h, 1); }
void Paint::NoClip() {
    GdipResetClip(h);
    if (limited_) {   // back to the Limit box (set at the identity transform, so undo and redo any Translate)
        GdipTranslateWorldTransform(h, -tx_, -ty_, 1);
        GdipSetClipRect(h, vx_, vy_, vw_ - vx_, vh_ - vy_, 0);
        GdipTranslateWorldTransform(h, tx_, ty_, 1);
    }
}

std::wstring Fit(const std::wstring& s, Font& f, float maxW) {
    if (maxW <= 0 || Measure(s, f).w <= maxW + 0.5f) return s;
    const std::wstring dots = L"...";
    size_t lo = 0, hi = s.size();
    while (lo < hi) {   // the longest start of s that still fits with the dots
        size_t mid = (lo + hi + 1) / 2;
        std::wstring t = s.substr(0, mid);
        while (!t.empty() && t.back() == L' ') t.pop_back();
        if (Measure(t + dots, f).w <= maxW + 0.5f) lo = mid;
        else hi = mid - 1;
    }
    std::wstring t = s.substr(0, lo);
    while (!t.empty() && t.back() == L' ') t.pop_back();
    return t.empty() ? dots : t + dots;
}

SizeF Measure(const std::wstring& s, Font& f, float maxW) {
    if (s.empty() || !f.h) return { 0, f.px * 1.25f };
    std::u16string key = U16(s);
    key += u'\x1f';
    for (char c : std::to_string((int)std::lround(f.px * 100)) + (f.bold ? "b" : "m") + std::to_string((int)std::lround(maxW * 10))) key += (char16_t)c;
    auto hit = g_measured.find(key);
    if (hit != g_measured.end()) return hit->second;
    SizeF out = MeasureNow(s, f, maxW);
    if (g_measured.size() > 4096) g_measured.clear();
    g_measured.emplace(std::move(key), out);
    return out;
}

SizeF MeasureNow(const std::wstring& s, Font& f, float maxW) {
    if (s.empty() || !f.h) return { 0, f.px * 1.25f };
    if (!g_measureG) {
        g_measureImg = new Image(4, 4);
        GdipGetImageGraphicsContext(g_measureImg->bmp, &g_measureG);
        if (g_measureG) GdipSetTextRenderingHint(g_measureG, 4);
    }
    if (!g_measureG) return { s.size() * f.px * 0.55f, f.px * 1.25f };
    std::u16string u = U16(s);
    TextOpts o;
    o.vcenter = false;
    o.wrap = maxW > 0;
    o.ellipsis = false;
    H fmt = Format(o, true);
    GpRectF lr{ 0, 0, maxW > 0 ? maxW : 100000.f, 100000.f };
    GpRectF box{};
    int fitted = 0, lines = 0;
    GdipMeasureString(g_measureG, u.c_str(), (int)u.size(), f.h, &lr, fmt, &box, &fitted, &lines);
    GdipDeleteStringFormat(fmt);
    return { box.Width, box.Height };
}

}  // namespace gfx
