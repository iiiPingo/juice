#include "ui.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <memory>

namespace ui {

using namespace gfx;

gfx::Font& Fnt(bool bold, float px) {
    static auto& cache = *new std::map<std::pair<bool, int>, std::unique_ptr<gfx::Font>>;   // never destroyed: GDI+ is gone by then
    int key = (int)std::lround(px * 4);
    auto& slot = cache[{ bold, key }];
    if (!slot) slot.reset(new gfx::Font(bold, key / 4.f));
    return *slot;
}

static float Clamp01(float v) { return v < 0 ? 0 : v > 1 ? 1 : v; }
static ARGB Alpha(ARGB c, float a) { return WithAlpha(c, (int)std::lround(255 * Clamp01(a) * (A(c) / 255.f))); }
static const ARGB kWhite = Argb(255, 255, 255, 255);
static const ARGB kBlack = Argb(255, 0, 0, 0);

void Ui::Text(const std::wstring& t, const RectF& r, ARGB c, float kitPx, bool bold, Align a) const {
    TextOpts o;
    o.align = a;
    g.Text(t, T(bold, kitPx), r, c, o);
}

float Ui::Width(const std::wstring& t, float kitPx, bool bold) const { return Measure(t, T(bold, kitPx)).w; }

void Ui::Halo(const RectF& r, float rad, ARGB c, float strength) const {
    if (!fx || strength <= .01f) return;
    for (int i = 1; i <= 4; i++) {
        float d = S(i * 1.5f);
        g.Stroke({ r.x - d, r.y - d, r.w + 2 * d, r.h + 2 * d }, rad + d, Alpha(c, strength * (1 - i / 5.f)), S(1.8f));
    }
}

void Ui::Card(const RectF& r, float hover) const {
    float rad = S(16);
    Halo(r, rad, L.accent, hover * .22f);
    g.Fill(r, rad, L.card);
    if (hover > .01f) g.Fill(r, rad, Alpha(L.accent, .07f * hover));
    g.Stroke(r, rad, Mix(L.border, L.accent, .7f * hover), S(1));
}

void Ui::Toggle(float x, float y, float on, float knob, const Fx& f) const {
    RectF r{ x, y, S(44), S(24) };
    Halo(r, S(12), L.accent, f.hover * .3f);
    g.Fill(r, S(12), Mix(Mix(L.track, L.accent, .35f * f.hover), L.accent, on));
    float stretch = S(4) * Clamp01(f.press);
    ARGB col = Mix(kWhite, Argb(255, 0x16, 0x16, 0x16), on);
    RectF disc{ x + S(3) + knob * (S(20) - stretch), y + S(3), S(18) + stretch, S(18) };
    g.Fill(disc, S(9), col);
}

void Ui::Ripple(const RectF& r, float rad, float pulse) const {
    if (!fx || pulse < 0) return;
    float k = pulse < .15f ? pulse / .15f : std::pow((1 - pulse) / .85f, 2.f);
    g.Fill(r, rad, Alpha(L.accent, .1f * k));
    Halo(r, rad, L.accentText, .5f * k);
}

void Ui::DrawIcon(const RectF& r, Icon icon, ARGB c) const {
    float cx = r.CX(), cy = r.CY();
    float w = S(2);
    switch (icon) {
        case Icon::Plus:
            g.Line(cx - S(6.5f), cy, cx + S(6.5f), cy, c, w, true);
            g.Line(cx, cy - S(6.5f), cx, cy + S(6.5f), c, w, true);
            break;
        case Icon::Minus: g.Line(cx - S(6.5f), cy, cx + S(6.5f), cy, c, w, true); break;
        case Icon::Up:
        case Icon::Down: {
            float d = icon == Icon::Up ? -1.f : 1.f;
            gfx::Path p;
            p.Start();
            p.Line(cx - S(5), cy - d * S(2.5f), cx, cy + d * S(2.5f));
            p.Line(cx, cy + d * S(2.5f), cx + S(5), cy - d * S(2.5f));
            g.StrokePath(p, c, S(1.8f), true);
            break;
        }
        case Icon::Pencil: {
            // a slanted pencil: body, tip and a short line under it
            float k = S(1);
            g.Line(cx - 4.5f * k, cy + 4.5f * k, cx + 3.5f * k, cy - 3.5f * k, c, S(3.2f), true);
            g.Line(cx - 6 * k, cy + 6.5f * k, cx - 2 * k, cy + 6.5f * k, c, S(1.4f), true);
            break;
        }
    }
}

void Ui::Button(const RectF& r, const std::wstring& label, int kind, const Fx& f) const {
    float k = 1 - .055f * f.press + .024f * Bump(f.pulse);
    g.ScaleAbout(r.CX(), r.CY(), k);
    float rad = r.h / 2;   // Capsule
    ARGB text = L.text, fill, edge;
    if (kind == 1) {
        Halo(r, rad, L.accent, f.hover * .45f);
        fill = Mix(L.accent, kWhite, .14f * f.hover);
        text = L.ink;
        edge = 0;
    } else if (kind == 2) {
        fill = Alpha(L.accent, .14f * f.hover);
        text = Mix(L.sub, L.text, f.hover);
        edge = Alpha(L.accent, .35f * f.hover);
    } else if (kind == 3) {
        text = L.red;
        fill = Mix(L.inner, L.red, .18f * f.hover);
        edge = Mix(L.border, L.red, .6f * f.hover);
    } else {
        fill = Mix(L.inner, L.accent, .14f * f.hover);
        edge = Mix(L.border, L.accent, .65f * f.hover);
    }
    if (kind != 2) fill = Mix(fill, kBlack, .1f * std::max(0.f, f.press));
    g.Fill(r, rad, fill);
    if (A(edge)) g.Stroke(r, rad, edge, S(1));
    if (label == L"+" || label == L"-") DrawIcon(r, label == L"+" ? Icon::Plus : Icon::Minus, text);
    else Text(label, r.Inset(S(6), 0), text, 13, kind == 1, Align::Center);
    Ripple(r, rad, f.pulse);
    g.Restore();
}

void Ui::IconButton(const RectF& r, Icon icon, const Fx& f, bool enabled) const {
    float k = 1 - .055f * f.press + .024f * Bump(f.pulse);
    g.ScaleAbout(r.CX(), r.CY(), k);
    float rad = r.h / 2;
    ARGB fill = Mix(L.inner, L.accent, .14f * f.hover), edge = Mix(L.border, L.accent, .65f * f.hover);
    fill = Mix(fill, kBlack, .1f * std::max(0.f, f.press));
    if (!enabled) {
        g.Stroke(r, rad, Alpha(L.border, .6f), S(1));
        DrawIcon(r, icon, Alpha(L.dim, .5f));
    } else {
        g.Fill(r, rad, fill);
        g.Stroke(r, rad, edge, S(1));
        DrawIcon(r, icon, Mix(L.sub, L.text, f.hover));
        Ripple(r, rad, f.pulse);
    }
    g.Restore();
}

float Ui::SegmentsTotal(const std::vector<float>& w) const {
    float t = S(8);
    for (float v : w) t += v;
    return t;
}

std::vector<float> Ui::SegWidths(const std::vector<std::wstring>& items, float maxW, float pad) const {
    std::vector<float> w;
    float total = S(8);
    for (auto& it : items) {
        w.push_back(Width(it, 12) + S(pad));
        total += w.back();
    }
    if (maxW > 0 && total > maxW) {
        float f = (maxW - S(8)) / (total - S(8));
        for (float& v : w) v *= f;
    }
    return w;
}

void Ui::Segments(float x, float y, const std::vector<std::wstring>& items, const std::vector<float>& w, int selected, float pillX, float pillW,
                  const std::vector<Fx>& itemFx) const {
    float total = SegmentsTotal(w);
    RectF all{ x, y, total, S(34) };
    float rad = S(17), inner = S(13);
    g.Fill(all, rad, L.card);
    g.Stroke(all, rad, L.border, S(1));
    RectF pill{ pillX, y + S(4), pillW, S(26) };
    g.Fill(pill, inner, Mix(L.inner, L.accent, .24f));
    g.Stroke(pill, inner, Alpha(L.accent, .4f), S(1));
    float cx = x + S(4);
    for (size_t i = 0; i < items.size(); i++) {
        RectF r{ cx, y + S(4), w[i], S(26) };
        const Fx& f = i < itemFx.size() ? itemFx[i] : Fx();
        g.ScaleAbout(r.CX(), r.CY(), 1 - .08f * f.press + .03f * Bump(f.pulse));
        if ((int)i != selected) g.Fill(r, inner, Alpha(L.accent, .15f * f.hover));
        Text(items[i], r, Mix((int)i == selected ? L.text : L.sub, L.text, f.hover), 12, false, Align::Center);
        g.Restore();
        cx += w[i];
    }
}

void Ui::Swatch(float cx, float cy, float radius, ARGB color, const Fx& f, float ring, bool plus) const {
    float shown = std::max(ring, f.hover * .7f), rad = radius + S(1.2f) * f.hover - S(.9f) * std::max(0.f, f.press);
    if (shown > .02f) {
        float outer = radius + S(2.6f) + S(1.4f) * shown - S(.5f) * f.press;
        ARGB tone = Mix(Mix(L.card, L.text, .35f), L.text, ring);
        g.Stroke({ cx - outer, cy - outer, outer * 2, outer * 2 }, outer, Alpha(tone, shown), S(1.8f));
    }
    RectF disc{ cx - rad, cy - rad, rad * 2, rad * 2 };
    if (plus) {
        g.Fill(disc, rad, Mix(L.inner, L.hover, f.hover));
        g.StrokeV(disc.Inset(.5f), rad - .5f, Argb(46, 255, 255, 255), Argb(12, 255, 255, 255), 1.f);
        DrawIcon(disc, Icon::Plus, Mix(L.sub, L.text, f.hover));
        return;
    }
    Halo(disc, rad, color, f.hover * .4f);
    g.FillV(disc, rad, Mix(color, kWhite, .14f), Mix(color, kBlack, .08f));
}

void Ui::Field(const RectF& r, float focus, float hover) const {
    float rad = r.h / 2;
    Halo(r, rad, L.accent, focus * .34f);
    g.Fill(r, rad, L.inner);
    g.Stroke(r, rad, Mix(L.border, L.accent, std::max(focus, hover * .55f)), S(1 + .5f * focus));
}

void Ui::Hairline(float x0, float x1, float y, ARGB c) const { g.FillRect({ x0, std::floor(y), x1 - x0, std::max(1.f, std::round(s * .75f)) }, c); }

void Ui::Mark(const RectF& r, ARGB c) const {
    // Juice's glass mark: a ring three quarters full and a bolt, in one colour
    float sz = r.w, th = std::max(1.6f, sz * .085f);
    RectF ring{ r.x + sz * .12f, r.y + sz * .12f, sz * .76f, sz * .76f };
    g.StrokeEllipse(ring, Alpha(c, .35f), th);
    g.Arc(ring, -90, 270, c, th, true);
    gfx::PointF pts[] = { { r.x + sz * .545f, r.y + sz * .27f }, { r.x + sz * .36f, r.y + sz * .535f }, { r.x + sz * .475f, r.y + sz * .535f },
                          { r.x + sz * .43f, r.y + sz * .73f },  { r.x + sz * .64f, r.y + sz * .455f }, { r.x + sz * .52f, r.y + sz * .455f } };
    gfx::Path p;
    p.Polygon(pts, 6);
    g.FillPath(p, c);
}

void Ui::Handle(const RectF& r, ARGB c) const {
    float d = S(2.2f), gap = S(4.6f), x0 = r.CX() - gap / 2 - d / 2, y0 = r.CY() - gap - d / 2;
    for (int row = 0; row < 3; row++)
        for (int col = 0; col < 2; col++) g.FillEllipse({ x0 + col * gap, y0 + row * gap, d, d }, c);
}

void Ui::FocusRing(const RectF& r, float rad) const {
    Halo(r, rad, L.accent, .34f);
    g.Stroke(r, rad, L.accentText, S(1.5f));
}

}  // namespace ui
