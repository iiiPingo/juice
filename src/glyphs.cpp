// Device and status symbols. Each shape is drawn into two coverage masks (body, holes) and composited by
// hand, so cut-outs stay anti-aliased and see-through. Geometry is the 1.5.0 tray icons', unchanged.
#include "glyphs.h"

#include <algorithm>
#include <cmath>
#include <memory>

using namespace gfx;

namespace {

// Unit-square coordinates -> pixels inside the box.
struct Box {
    float x, y, s;
    float X(float u) const { return x + u * s; }
    float Y(float v) const { return y + v * s; }
    float L(float d) const { return d * s; }
};

void AddRound(Path& p, const Box& b, float x0, float y0, float x1, float y1, float r) {
    p.Round({ b.X(x0), b.Y(y0), b.X(x1) - b.X(x0), b.Y(y1) - b.Y(y0) }, b.L(r));
}

void AddEllipse(Path& p, const Box& b, float cx, float cy, float rx, float ry) {
    p.Ellipse({ b.X(cx - rx), b.Y(cy - ry), b.L(rx * 2), b.L(ry * 2) });
}

const ARGB kWhite = Argb(255, 255, 255, 255);

// Body and holes of one device symbol. Small sizes (tray) keep only the cut-outs that stay readable.
void GlyphShapes(Kind kind, const Box& b, Paint& body, Paint& holes) {
    Path p, h;
    const bool detail = b.s >= 18;
    switch (kind) {
        case Kind::Mouse:
            AddRound(p, b, 0.21f, 0.03f, 0.79f, 0.97f, 0.29f);
            AddRound(h, b, 0.455f, 0.15f, 0.545f, 0.38f, 0.045f);  // scroll wheel
            if (detail) {
                AddRound(h, b, 0.485f, 0.00f, 0.515f, 0.15f, 0.0f);   // button split
                AddRound(h, b, 0.21f, 0.475f, 0.79f, 0.505f, 0.0f);   // palm line
            }
            break;
        case Kind::Keyboard: {
            AddRound(p, b, 0.02f, 0.21f, 0.98f, 0.79f, 0.11f);
            int cols = detail ? 7 : 5;
            float left = 0.10f, span = 0.80f, gap = detail ? 0.028f : 0.04f;
            float w = (span - gap * (cols - 1)) / cols;
            for (int row = 0; row < 2; row++)
                for (int k = 0; k < cols; k++) {
                    float x = left + k * (w + gap), y = 0.31f + row * 0.135f;
                    AddRound(h, b, x, y, x + w, y + 0.09f, detail ? 0.015f : 0.0f);
                }
            AddRound(h, b, 0.28f, 0.60f, 0.72f, 0.68f, detail ? 0.03f : 0.0f);  // space bar
            break;
        }
        case Kind::Gamepad: {
            auto X = [&](float u) { return b.X(u); };
            auto Y = [&](float v) { return b.Y(v); };
            p.Start();
            p.Line(X(0.29f), Y(0.21f), X(0.71f), Y(0.21f));
            p.Bezier(X(0.71f), Y(0.21f), X(0.86f), Y(0.21f), X(0.93f), Y(0.33f), X(0.98f), Y(0.62f));
            p.Bezier(X(0.98f), Y(0.62f), X(1.01f), Y(0.80f), X(0.87f), Y(0.86f), X(0.78f), Y(0.76f));
            p.Bezier(X(0.78f), Y(0.76f), X(0.73f), Y(0.70f), X(0.70f), Y(0.63f), X(0.62f), Y(0.63f));
            p.Line(X(0.62f), Y(0.63f), X(0.38f), Y(0.63f));
            p.Bezier(X(0.38f), Y(0.63f), X(0.30f), Y(0.63f), X(0.27f), Y(0.70f), X(0.22f), Y(0.76f));
            p.Bezier(X(0.22f), Y(0.76f), X(0.13f), Y(0.86f), X(-0.01f), Y(0.80f), X(0.02f), Y(0.62f));
            p.Bezier(X(0.02f), Y(0.62f), X(0.07f), Y(0.33f), X(0.14f), Y(0.21f), X(0.29f), Y(0.21f));
            p.Close();
            AddRound(h, b, 0.17f, 0.385f, 0.37f, 0.445f, 0.0f);  // d-pad
            AddRound(h, b, 0.24f, 0.315f, 0.30f, 0.515f, 0.0f);
            AddEllipse(h, b, 0.67f, 0.46f, 0.05f, 0.05f);  // buttons
            AddEllipse(h, b, 0.77f, 0.36f, 0.05f, 0.05f);
            break;
        }
        case Kind::Headphones:
        case Kind::Headset: {
            // Studio headphones: a thick band that stops short of the cups, and angled cups with a peg on top
            // (so the shape reads from far away, even at tray size).
            bool mic = kind == Kind::Headset;
            float yb = mic ? 0.80f : 0.94f;
            body.Arc({ b.X(0.12f), b.Y(0.05f), b.L(0.76f), b.L(0.76f) }, 180, 180, kWhite, b.L(0.105f), false);
            for (int side = 0; side < 2; side++) {
                auto X = [&](float u) { return b.X(side ? 1.f - u : u); };
                Path cup;
                cup.Start();
                cup.Line(X(0.13f), b.Y(0.62f), X(0.34f), b.Y(0.52f));
                cup.Line(X(0.34f), b.Y(0.52f), X(0.34f), b.Y(yb - 0.05f));
                cup.Line(X(0.34f), b.Y(yb - 0.05f), X(0.25f), b.Y(yb));
                cup.Line(X(0.25f), b.Y(yb), X(0.15f), b.Y(yb - 0.08f));
                cup.Close();
                body.FillPath(cup, kWhite);
                body.StrokePath(cup, kWhite, b.L(0.05f), true);   // rounds every corner
            }
            if (mic) {
                body.Bezier(b.X(0.22f), b.Y(0.80f), b.X(0.24f), b.Y(0.96f), b.X(0.34f), b.Y(0.96f), b.X(0.46f), b.Y(0.95f), kWhite, b.L(0.06f), true);
                AddRound(p, b, 0.44f, 0.89f, 0.60f, 1.0f, 0.04f);
            }
            break;
        }
        case Kind::Earbuds:
            AddEllipse(p, b, 0.28f, 0.26f, 0.21f, 0.21f);
            AddRound(p, b, 0.31f, 0.26f, 0.46f, 0.95f, 0.075f);
            AddEllipse(p, b, 0.72f, 0.26f, 0.21f, 0.21f);
            AddRound(p, b, 0.54f, 0.26f, 0.69f, 0.95f, 0.075f);
            AddEllipse(h, b, 0.22f, 0.23f, 0.06f, 0.06f);  // speaker openings
            AddEllipse(h, b, 0.78f, 0.23f, 0.06f, 0.06f);
            break;
        default:
            AddEllipse(p, b, 0.5f, 0.5f, 0.42f, 0.42f);
            break;
    }
    body.FillPath(p, kWhite);
    holes.FillPath(h, kWhite);
}

void SymbolShapes(Sym sym, const Box& b, Paint& body, Paint& holes) {
    Path p, h;
    switch (sym) {
        case Sym::BudLeft:
            AddEllipse(p, b, 0.42f, 0.30f, 0.27f, 0.27f);
            AddRound(p, b, 0.47f, 0.30f, 0.67f, 0.97f, 0.10f);
            AddEllipse(h, b, 0.34f, 0.27f, 0.08f, 0.08f);
            break;
        case Sym::BudRight:
            AddEllipse(p, b, 0.58f, 0.30f, 0.27f, 0.27f);
            AddRound(p, b, 0.33f, 0.30f, 0.53f, 0.97f, 0.10f);
            AddEllipse(h, b, 0.66f, 0.27f, 0.08f, 0.08f);
            break;
        case Sym::Case:
            AddRound(p, b, 0.06f, 0.18f, 0.94f, 0.86f, 0.25f);
            AddRound(h, b, 0.00f, 0.42f, 1.00f, 0.49f, 0.0f);  // lid line
            AddEllipse(h, b, 0.50f, 0.67f, 0.06f, 0.06f);       // status light
            break;
        case Sym::Bolt: {
            PointF pts[] = { { b.X(0.60f), b.Y(0.02f) }, { b.X(0.16f), b.Y(0.58f) }, { b.X(0.46f), b.Y(0.58f) },
                             { b.X(0.38f), b.Y(0.98f) }, { b.X(0.84f), b.Y(0.40f) }, { b.X(0.54f), b.Y(0.40f) } };
            p.Polygon(pts, 6);
            break;
        }
        case Sym::Moon:
            AddEllipse(p, b, 0.48f, 0.52f, 0.42f, 0.42f);
            AddEllipse(h, b, 0.68f, 0.36f, 0.36f, 0.36f);
            break;
    }
    body.FillPath(p, kWhite);
    holes.FillPath(h, kWhite);
}

// out = color * coverage over out (premultiplied).
void Over(Image& out, int x, int y, ARGB c, int cov) {
    if (x < 0 || y < 0 || x >= out.w || y >= out.h || cov <= 0) return;
    int a = A(c) * cov / 255;
    if (a <= 0) return;
    uint32_t& d = out.At(x, y);
    int inv = 255 - a;
    int da = (int)(d >> 24), dr = (int)((d >> 16) & 255), dg = (int)((d >> 8) & 255), db = (int)(d & 255);
    int na = a + da * inv / 255;
    int nr = R(c) * a / 255 + dr * inv / 255;
    int ng = G(c) * a / 255 + dg * inv / 255;
    int nb = B(c) * a / 255 + db * inv / 255;
    d = ((uint32_t)std::min(255, na) << 24) | ((uint32_t)std::min(255, nr) << 16) | ((uint32_t)std::min(255, ng) << 8) | (uint32_t)std::min(255, nb);
}

template <class Fn>
void Masked(Image& out, ARGB color, Fn shapes) {
    Image body(out.w, out.h), holes(out.w, out.h);
    {
        Paint gb(body), gh(holes);
        shapes(gb, gh);
    }
    for (int y = 0; y < out.h; y++)
        for (int x = 0; x < out.w; x++) {
            int a = body.Alpha(x, y) * (255 - holes.Alpha(x, y)) / 255;
            Over(out, x, y, color, a);
        }
}

}  // namespace

void DrawGlyph(Image& out, Kind kind, ARGB color, float x, float y, float side) {
    Box b{ x, y, side };
    Masked(out, color, [&](Paint& gb, Paint& gh) { GlyphShapes(kind, b, gb, gh); });
}

void DrawSymbol(Image& out, Sym sym, ARGB color, float x, float y, float side) {
    Box b{ x, y, side };
    Masked(out, color, [&](Paint& gb, Paint& gh) { SymbolShapes(sym, b, gb, gh); });
}

// How much of the ring's inner circle each symbol may use (wide shapes need a little less).
static float GlyphScale(Kind k) {
    switch (k) {
        case Kind::Mouse: return 0.90f;
        case Kind::Gamepad: return 0.92f;
        case Kind::Keyboard: return 0.94f;
        case Kind::Earbuds: return 0.86f;
        default: return 0.80f;
    }
}

void DrawRingIcon(Image& out, Kind kind, int pct, ARGB fg, ARGB fill) {
    int s = out.w;
    float t = s >= 32 ? 3.0f : (s >= 20 ? 2.0f : 1.5f);  // ring thickness
    float r = s / 2.0f - t / 2.0f;
    float c = s / 2.0f;
    RectF ring{ c - r, c - r, 2 * r, 2 * r };
    Masked(out, WithAlpha(fg, A(fg) * 70 / 255), [&](Paint& gb, Paint&) { gb.StrokeEllipse(ring, kWhite, t); });   // dim track
    if (pct > 0)
        Masked(out, fill, [&](Paint& gb, Paint&) {
            if (pct >= 100) gb.StrokeEllipse(ring, kWhite, t);
            else gb.Arc(ring, -90.f, std::max(360.f * pct / 100.f, 12.f), kWhite, t, false);   // a sliver stays visible at 1-3 %
        });
    float inner = s - 2 * t - 2.0f;
    int side = (int)std::lround(inner * GlyphScale(kind));
    int off = (s - side) / 2;
    if (side > 4) DrawGlyph(out, kind, fg, (float)off, (float)off, (float)side);
}

void DrawNumberIcon(Image& out, const std::wstring& text, ARGB color) {
    int size = out.w;
    Masked(out, color, [&](Paint& gb, Paint&) {
        float em = text.size() >= 3 ? size * 0.62f : size * 0.86f;
        for (; em > 6; em -= 0.5f) {
            Font f(true, em);
            SizeF z = Measure(text, f);
            if (z.w - em * 0.25f <= size + 1) {
                TextOpts o;
                o.align = Align::Center;
                o.ellipsis = false;
                gb.Text(text, f, { -size * 0.5f, 0, size * 2.0f, (float)size }, kWhite, o);
                break;
            }
        }
    });
}

void DrawLogo(Paint& g, const RectF& r, const Look& L) {
    // the exe icon: accent squircle (darker at the top), a ring three quarters full and a bolt
    float s = r.w, rad = s * 0.24f;
    g.FillV(r, rad, Mix(L.accent, Argb(255, 0, 0, 0), 0.22f), Mix(L.accent, Argb(255, 255, 255, 255), 0.06f));
    g.StrokeV(r.Inset(0.5f), rad - 0.5f, Argb(60, 255, 255, 255), Argb(0, 255, 255, 255), 1);
    float th = std::max(1.5f, s * 0.085f);
    RectF ring{ r.x + s * 0.21f, r.y + s * 0.21f, s * 0.58f, s * 0.58f };
    g.StrokeEllipse(ring, Argb(90, 255, 255, 255), th);
    g.Arc(ring, -90, 270, Argb(255, 255, 255, 255), th, true);
    PointF pts[] = { { r.x + s * 0.560f, r.y + s * 0.30f }, { r.x + s * 0.385f, r.y + s * 0.535f }, { r.x + s * 0.490f, r.y + s * 0.535f },
                     { r.x + s * 0.445f, r.y + s * 0.71f }, { r.x + s * 0.620f, r.y + s * 0.465f }, { r.x + s * 0.515f, r.y + s * 0.465f } };
    Path p;
    p.Polygon(pts, 6);
    g.FillPath(p, Argb(255, 255, 255, 255));
}
