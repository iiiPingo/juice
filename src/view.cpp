// The widget (pill, compact, full) and the right-click menu, in DrinkUIKit's style. Sizes are kit pixels (100% scale)
// times `scale`, so the same code is sharp at every Windows scale and zoom step; every text is measured, never assumed to fit.
#include "view.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <memory>
#include <tuple>

using namespace gfx;

namespace {

std::wstring Pct(int v) { return v < 0 ? L"?" : std::to_wstring(v) + L"%"; }

const ARGB kBlack = Argb(255, 0, 0, 0);

// A glyph drawn at whole pixels into its own small picture, then copied 1:1 (stays crisp at any scale).
// The small pictures are kept: drawing each glyph again for every frame was wasted work.
Image& KeptSymbol(int what, ARGB c, int s, void (*draw)(Image&, int, ARGB, int)) {
    static auto& kept = *new std::map<std::tuple<int, ARGB, int>, std::unique_ptr<Image>>;   // never destroyed: GDI+ is gone by then
    auto key = std::make_tuple(what, c, s);
    auto it = kept.find(key);
    if (it != kept.end()) return *it->second;
    if (kept.size() > 256) kept.clear();
    Image* img = new Image(s, s);
    draw(*img, what, c, s);
    kept[key].reset(img);
    return *img;
}

void Glyph(Paint& g, Kind k, ARGB c, float x, float y, float side);
void Symbol(Paint& g, Sym sym, ARGB c, float x, float y, float side);
}  // namespace

void DrawKeptGlyph(Paint& g, Kind k, ARGB c, float x, float y, float side) { Glyph(g, k, c, x, y, side); }
void DrawKeptSymbol(Paint& g, Sym sym, ARGB c, float x, float y, float side) { Symbol(g, sym, c, x, y, side); }

namespace {
void Glyph(Paint& g, Kind k, ARGB c, float x, float y, float side) {
    int px = (int)std::lround(x), py = (int)std::lround(y), s = std::max(4, (int)std::lround(side));
    Image& img = KeptSymbol((int)k, c, s, [](Image& im, int w, ARGB cc, int ss) { DrawGlyph(im, (Kind)w, cc, 0, 0, (float)ss); });
    g.Copy(img, (float)px, (float)py);
}

void Symbol(Paint& g, Sym sym, ARGB c, float x, float y, float side) {
    int px = (int)std::lround(x), py = (int)std::lround(y), s = std::max(4, (int)std::lround(side));
    Image& img = KeptSymbol(100 + (int)sym, c, s, [](Image& im, int w, ARGB cc, int ss) { DrawSymbol(im, (Sym)(w - 100), cc, 0, 0, (float)ss); });
    g.Copy(img, (float)px, (float)py);
}

ARGB PctColor(const Look& L, const DevRow& r) {
    if (r.stale) return L.dim;
    return r.tone == Tone::Low || r.tone == Tone::Warn ? ToneColor(L, r.tone) : L.text;
}

// the bar's colour: the accent, or the tone's own when it warns
ARGB BarColor(const Look& L, Tone t) {
    switch (t) {
        case Tone::Low: return L.low;
        case Tone::Warn: return L.warn;
        case Tone::Charging: return L.charge;
        case Tone::Stale: return L.stale;
        default: return L.accent;
    }
}

// the flat bar of the kit's slider: track, then the filled part, round ends
void LevelBar(Paint& g, const RectF& r, float fraction, ARGB fill, ARGB track) {
    float rad = r.h / 2;
    g.Fill(r, rad, track);
    fraction = std::max(0.f, std::min(1.f, fraction));
    if (fraction <= 0) return;
    g.Fill({ r.x, r.y, std::max(r.h, r.w * fraction), r.h }, rad, fill);
}

// ---- sizes, kit pixels ----
const float kMargin = 9;                                       // see-through ring round the body (halo, shadow)
const float kPillH = 40, kPillPadX = 16, kPillIcon = 20, kPillGap = 8, kPillBetween = 16;
const float kRowH = 34, kRowPadX = 12, kRowPadY = 8;
const float kFullW = 264, kFullWNames = 304, kFullPad = 10, kTileGap = 6, kTileRadius = 12;

}  // namespace

ARGB ToneColor(const Look& L, Tone t) {
    switch (t) {
        case Tone::Low: return L.low;
        case Tone::Warn: return L.warn;
        case Tone::Charging: return L.charge;
        case Tone::Stale: return L.stale;
        default: return L.text;
    }
}

std::wstring AlertLabel(int v) { return v == 0 ? L"Off" : std::to_wstring(v) + L"%"; }

WidgetStyle ParseWidgetStyle(int v) { return v == 1 ? WidgetStyle::Compact : v == 2 ? WidgetStyle::Full : WidgetStyle::Pill; }

// ================================================================== widget

namespace {
float TileBase(bool names) { return names ? 56.f : 48.f; }
float TileHeight(const DevRow& r, bool names) { return TileBase(names) + (r.buds ? 26.f : 0.f); }
float PctWidth(const ui::Ui& u, const DevRow& r, float kitPx) { return std::max(u.Width(Pct(r.percent), kitPx, true), u.Width(L"100%", kitPx, true) * 0.9f); }
}  // namespace

float FullPctWidth(const ui::Ui& u) { return std::max(46 * u.s, u.Width(L"100%", 15, true) + 4 * u.s); }

static void BodySize(const WidgetModel& m, float s, float& w, float& h) {
    // measured with the same fonts as the painting
    Image probe(2, 2);
    Paint g(probe);
    Look L = MakeLook(ThemeMode::Oled, kDefaultAccent);
    ui::Ui u{ g, L, s };
    if (m.style == WidgetStyle::Pill) {
        h = kPillH * s;
        if (m.rows.empty()) {
            w = (u.Width(m.anyKnown ? L"All devices are hidden" : L"Looking for your devices...", 13) + 2 * kPillPadX * s);
            return;
        }
        float x = kPillPadX * s;
        for (size_t i = 0; i < m.rows.size(); i++) {
            if (i) x += kPillBetween * s;
            x += (kPillIcon + kPillGap) * s + PctWidth(u, m.rows[i], 14);
            if (m.rows[i].charging || m.rows[i].stale) x += 17 * s;
        }
        w = x + kPillPadX * s;
    } else if (m.style == WidgetStyle::Compact) {
        float nameW = 0;
        if (m.showNames)
            for (auto& r : m.rows) nameW = std::max(nameW, std::min(130 * s, u.Width(r.name, 12.5f)));
        float pctW = 0;
        for (auto& r : m.rows) pctW = std::max(pctW, PctWidth(u, r, 14) + (r.charging || r.stale ? 17 * s : 0));
        if (m.rows.empty()) {
            w = u.Width(m.anyKnown ? L"All devices are hidden" : L"Looking for your devices...", 13) + 2 * kRowPadX * s;
            h = (kRowH + 2 * kRowPadY) * s;
            return;
        }
        pctW = std::max(pctW, u.Width(L"100%", 14, true));
        w = 2 * kRowPadX * s + (kPillIcon + 10) * s + (nameW > 0 ? nameW + 10 * s : 0) + pctW;
        h = (2 * kRowPadY + kRowH * (float)m.rows.size()) * s;
    } else {
        w = (m.showNames ? kFullWNames : kFullW) * s;
        float lh = kFullPad * 2;
        if (m.rows.empty()) lh += 48;
        for (size_t i = 0; i < m.rows.size(); i++) lh += TileHeight(m.rows[i], m.showNames) + (i ? kTileGap : 0);
        h = lh * s;
    }
}

void WidgetSize(const WidgetModel& m, float s, int& w, int& h) {
    float bw, bh;
    BodySize(m, s, bw, bh);
    float mg = std::ceil(kMargin * s);
    w = (int)std::ceil(bw) + 2 * (int)mg;
    h = (int)std::ceil(bh) + 2 * (int)mg;
}

RectF WidgetBody(const WidgetModel& m, float s) {
    float bw, bh;
    BodySize(m, s, bw, bh);
    float mg = std::ceil(kMargin * s);
    return { mg, mg, std::ceil(bw), std::ceil(bh) };
}

void PaintWidget(Image& img, const WidgetModel& m, const Look& L, float s, const WidgetFx& fx, bool effects) {
    Paint g(img);
    ui::Ui u{ g, L, s, effects };
    g.Clear(0);
    RectF body = WidgetBody(m, s);
    float rad = m.style == WidgetStyle::Pill ? body.h / 2 : m.style == WidgetStyle::Compact ? 16 * s : 18 * s;
    float k = 1 - .03f * fx.press;
    g.ScaleAbout(body.CX(), body.CY(), k);
    // a soft shadow (the kit's floating panels), the accent halo on hover, then the body and its edge
    u.Halo(body, rad, kBlack, .5f);
    u.Halo(body, rad, L.accent, fx.hover * .3f);
    g.Fill(body, rad, L.raised);
    g.Stroke(body, rad, Mix(L.edge, L.accent, .7f * fx.hover), s);

    auto empty = [&]() {
        TextOpts o;
        o.align = Align::Center;
        u.Text(m.anyKnown ? L"All devices are hidden" : L"Looking for your devices...", body.Inset(12 * s, 0), L.sub, 13, false, Align::Center);
    };

    if (m.style == WidgetStyle::Pill) {
        if (m.rows.empty()) {
            empty();
            g.Restore();
            return;
        }
        float x = body.x + kPillPadX * s, cy = body.CY();
        for (size_t i = 0; i < m.rows.size(); i++) {
            const DevRow& r = m.rows[i];
            if (i) {
                float dx = x + (kPillBetween * s) / 2 - kPillBetween * s / 2;
                (void)dx;
                x += kPillBetween * s / 2;
                g.FillRect({ std::round(x), std::round(cy - 8 * s), std::max(1.f, std::round(s)), std::round(16 * s) }, L.border);
                x += kPillBetween * s / 2;
            }
            float is = kPillIcon * s;
            Glyph(g, r.kind, r.stale ? L.stale : L.text, x, cy - is / 2, is);
            x += (kPillIcon + kPillGap) * s;
            float pw = PctWidth(u, r, 14);
            u.Text(Pct(r.percent), { x, body.y, pw + 4 * s, body.h }, PctColor(L, r), 14, true);
            x += pw;
            if (r.charging || r.stale) {
                float ss = 13 * s;
                Symbol(g, r.stale ? Sym::Moon : Sym::Bolt, r.stale ? L.stale : L.charge, x + 4 * s, cy - ss / 2, ss);
                x += 17 * s;
            }
        }
    } else if (m.style == WidgetStyle::Compact) {
        if (m.rows.empty()) {
            empty();
            g.Restore();
            return;
        }
        float y = body.y + kRowPadY * s;
        float x0 = body.x + kRowPadX * s, x1 = body.R() - kRowPadX * s;
        for (size_t i = 0; i < m.rows.size(); i++) {
            const DevRow& r = m.rows[i];
            RectF row{ x0, y, x1 - x0, kRowH * s };
            if (i) g.FillRect({ row.x, std::round(row.y), row.w, std::max(1.f, std::round(s)) }, ui::AlphaMul(L.border, .6f));
            float is = kPillIcon * s;
            Glyph(g, r.kind, r.stale ? L.stale : L.text, row.x, row.CY() - is / 2, is);
            float pw = PctWidth(u, r, 14);
            float right = row.R();
            u.Text(Pct(r.percent), { right - pw - 2 * s, row.y, pw + 4 * s, row.h }, PctColor(L, r), 14, true, Align::Right);
            right -= pw + 4 * s;
            if (r.charging || r.stale) {
                float ss = 13 * s;
                Symbol(g, r.stale ? Sym::Moon : Sym::Bolt, r.stale ? L.stale : L.charge, right - ss, row.CY() - ss / 2, ss);
                right -= ss + 4 * s;
            }
            if (m.showNames) {
                float nx = row.x + (kPillIcon + 10) * s;
                u.Text(r.name, { nx, row.y, std::max(10.f, right - nx - 6 * s), row.h }, r.stale ? L.dim : L.sub, 12.5f);
            }
            y += kRowH * s;
        }
    } else {
        if (m.rows.empty()) {
            RectF t{ body.x + kFullPad * s, body.y + kFullPad * s, body.w - 2 * kFullPad * s, 48 * s };
            g.Fill(t, kTileRadius * s, L.inner);
            u.Text(m.anyKnown ? L"All devices are hidden" : L"Looking for your devices...", t.Inset(12 * s, 0), L.sub, 12.5f, false, Align::Center);
            g.Restore();
            return;
        }
        float y = body.y + kFullPad * s, x0 = body.x + kFullPad * s, x1 = body.R() - kFullPad * s;
        for (const DevRow& r : m.rows) {
            float th = TileHeight(r, m.showNames) * s, base = TileBase(m.showNames) * s;
            RectF tile{ x0, y, x1 - x0, th };
            g.Fill(tile, kTileRadius * s, L.inner);
            g.Stroke(tile, kTileRadius * s, ui::AlphaMul(L.border, .8f), s);
            // the device's symbol on a small accent-tinted chip
            float chip = 32 * s;
            RectF c{ tile.x + 9 * s, tile.y + (base - chip) / 2, chip, chip };
            g.Fill(c, 10 * s, r.stale ? ui::AlphaMul(L.stale, .14f) : ui::AlphaMul(r.tone == Tone::Low ? L.low : r.tone == Tone::Warn ? L.warn : L.accent, .16f));
            float gs = 20 * s;
            Glyph(g, r.kind, r.stale ? L.stale : L.text, c.CX() - gs / 2, c.CY() - gs / 2, gs);
            float pctW = FullPctWidth(u);   // one width for every row, so the bars end on one line
            RectF p{ tile.R() - 12 * s - pctW, tile.y, pctW, base };
            u.Text(Pct(r.percent), p, PctColor(L, r), 15, true, Align::Right);
            float bx0 = c.R() + 11 * s, bx1 = p.x - 8 * s;
            float ss = 13 * s;
            if (r.stale || r.charging) {
                Symbol(g, r.stale ? Sym::Moon : Sym::Bolt, r.stale ? L.stale : L.charge, bx1 - ss, tile.y + (base - ss) / 2, ss);
                bx1 -= ss + 6 * s;
            }
            float barH = 6 * s;
            float barY = m.showNames ? tile.y + 35 * s : tile.y + (base - barH) / 2;
            if (m.showNames) u.Text(r.name, { bx0, tile.y + 8 * s, bx1 - bx0 + 6 * s, 20 * s }, r.stale ? L.dim : L.text, 12.5f);
            float lvl = r.shown >= 0 ? r.shown : (float)std::max(0, r.percent);
            LevelBar(g, { bx0, barY, std::max(barH, bx1 - bx0), barH }, lvl / 100.f, BarColor(L, r.tone), L.track);
            if (r.buds) {
                struct Part {
                    Sym sym;
                    int v;
                    bool chg;
                } parts[] = { { Sym::BudLeft, r.left, r.leftChg }, { Sym::BudRight, r.right, r.rightChg }, { Sym::Case, r.box, r.boxChg } };
                float rx0 = tile.x + 12 * s, colW = (tile.w - 24 * s) / 3;
                float rowTop = tile.y + base - 6 * s, rowH = 24 * s;
                float is = 14 * s, bs = 11 * s;
                ARGB pc = r.stale ? L.stale : L.sub;
                for (int i = 0; i < 3; i++) {
                    float cx = rx0 + colW * i;
                    Symbol(g, parts[i].sym, pc, cx, rowTop + (rowH - is) / 2, is);
                    std::wstring t = Pct(parts[i].v);
                    RectF tr{ cx + is + 4 * s, rowTop, colW - is - 4 * s, rowH };
                    u.Text(t, tr, pc, 11.5f);
                    if (parts[i].chg) Symbol(g, Sym::Bolt, L.charge, tr.x + u.Width(t, 11.5f) + 2 * s, rowTop + (rowH - bs) / 2, bs);
                }
            }
            y += th + kTileGap * s;
        }
    }
    g.Restore();
}

// A miniature of each style for the Settings picker. box is where it must fit (device px).
void PaintWidgetPreview(const ui::Ui& u, const RectF& box, WidgetStyle style, bool selected) {
    Paint& g = u.g;
    const Look& L = u.L;
    float s = u.s;
    ARGB tone = selected ? L.accentText : L.dim;
    if (style == WidgetStyle::Pill) {
        RectF p{ box.CX() - 36 * s, box.CY() - 11 * s, 72 * s, 22 * s };
        g.Fill(p, p.h / 2, L.raised);
        g.Stroke(p, p.h / 2, L.edge, s);
        g.Fill({ p.x + 10 * s, p.CY() - 4 * s, 8 * s, 8 * s }, 2.5f * s, L.sub);
        g.Fill({ p.x + 22 * s, p.CY() - 2 * s, 12 * s, 4 * s }, 2 * s, tone);
        g.FillRect({ std::round(p.x + 39 * s), std::round(p.CY() - 5 * s), std::max(1.f, std::round(s)), std::round(10 * s) }, L.border);
        g.Fill({ p.x + 44 * s, p.CY() - 4 * s, 8 * s, 8 * s }, 2.5f * s, L.sub);
        g.Fill({ p.x + 56 * s, p.CY() - 2 * s, 8 * s, 4 * s }, 2 * s, tone);
    } else if (style == WidgetStyle::Compact) {
        RectF p{ box.CX() - 26 * s, box.CY() - 17 * s, 52 * s, 34 * s };
        g.Fill(p, 9 * s, L.raised);
        g.Stroke(p, 9 * s, L.edge, s);
        for (int i = 0; i < 2; i++) {
            float y = p.y + 6 * s + i * 12 * s;
            g.Fill({ p.x + 8 * s, y + 1.5f * s, 7 * s, 7 * s }, 2.2f * s, L.sub);
            g.Fill({ p.R() - 22 * s, y + 3 * s, 14 * s, 4 * s }, 2 * s, tone);
        }
    } else {
        RectF p{ box.CX() - 34 * s, box.CY() - 22 * s, 68 * s, 44 * s };
        g.Fill(p, 11 * s, L.raised);
        g.Stroke(p, 11 * s, L.edge, s);
        for (int i = 0; i < 2; i++) {
            RectF t{ p.x + 5 * s, p.y + 5 * s + i * 18 * s, p.w - 10 * s, 15 * s };
            g.Fill(t, 6 * s, L.inner);
            g.Fill({ t.x + 4 * s, t.y + 3.5f * s, 8 * s, 8 * s }, 2.5f * s, ui::AlphaMul(tone, .6f));
            g.Fill({ t.x + 16 * s, t.CY() - 1.5f * s, t.w - 26 * s, 3 * s }, 1.5f * s, L.track);
            g.Fill({ t.x + 16 * s, t.CY() - 1.5f * s, (t.w - 26 * s) * (i ? .5f : .75f), 3 * s }, 1.5f * s, tone);
        }
    }
}

// ================================================================== right-click menu

namespace {
// Kit pixels (times the scale): rows 36 tall, a 7 px margin, radius 14, as the kit's DrawMenu. The soft shadow
// needs a margin of see-through picture around the card.
const float kMenuShadow = 14, kMenuPad = 7, kMenuRow = 36, kMenuSep = 13, kMenuRadius = 14, kMenuMinW = 200, kMenuMaxW = 340;
const float kMenuTextX = 18, kMenuEndPad = 40;

gfx::Font& MenuFont(float s) { return ui::Fnt(true, 13 * 1.1f * s); }

// The check mark (right side, as the kit) and the submenu chevron are drawn from strokes.
void MenuCheck(Paint& g, float x, float cy, ARGB c, float s) {
    Path path(false);
    path.Start();
    path.Line(x, cy, x + 4 * s, cy + 4 * s);
    path.Line(x + 4 * s, cy + 4 * s, x + 12 * s, cy - 4 * s);
    g.StrokePath(path, c, 1.8f * s, true);
}

void MenuChevron(Paint& g, float cx, float cy, ARGB c, float s) {
    float u = 3.4f * s;
    Path path(false);
    path.Start();
    path.Line(cx - u * 0.45f, cy - u, cx + u * 0.55f, cy);
    path.Line(cx + u * 0.55f, cy, cx - u * 0.45f, cy + u);
    g.StrokePath(path, c, 1.6f * s, true);
}
}  // namespace

MenuLayout LayoutMenu(const std::vector<MenuItem>& items, float s) {
    MenuLayout l;
    float textW = 0;
    for (auto& it : items)
        if (!it.separator) textW = std::max(textW, Measure(it.text, MenuFont(s)).w);
    float cw = std::ceil(std::min(kMenuMaxW * s, std::max(kMenuMinW * s, 12 * s + kMenuTextX * s + textW + kMenuEndPad * s)));
    float m = std::ceil(kMenuShadow * s);
    float y = m + kMenuPad * s;
    for (auto& it : items) {
        float h = (it.separator ? kMenuSep : kMenuRow) * s;
        l.rows.push_back({ m + 6 * s, std::round(y), cw - 12 * s, std::round(y + h) - std::round(y) });
        y += h;
    }
    float ch = std::ceil(y + kMenuPad * s - m);
    l.card = { m, m, cw, ch };
    l.w = (int)(cw + 2 * m);
    l.h = (int)(ch + 2 * m);
    return l;
}

int MenuItemAt(const MenuLayout& l, const std::vector<MenuItem>& items, float x, float y) {
    if (!l.card.Has(x, y)) return -1;
    for (size_t i = 0; i < items.size() && i < l.rows.size(); i++)
        if (!items[i].separator && y >= l.rows[i].y && y < l.rows[i].B()) return (int)i;
    return -1;
}

void PaintMenu(Image& img, const MenuLayout& l, const std::vector<MenuItem>& items, const Look& L, float s, int hot, int open) {
    Paint g(img);
    ui::Ui u{ g, L, s };
    g.Clear(0);
    const RectF& c = l.card;
    float rad = kMenuRadius * s;
    u.Halo(c, rad, kBlack, .5f);              // the kit's popup shadow
    g.Fill(c, rad, L.raised);                 // lifted so it floats over the cards
    g.Stroke(c, rad, L.edge, s);
    gfx::Font& font = MenuFont(s);
    for (size_t i = 0; i < items.size() && i < l.rows.size(); i++) {
        const MenuItem& it = items[i];
        RectF r = l.rows[i];
        if (it.separator) {
            float inset = 8 * s;
            g.FillRect({ r.x + inset, std::round(r.CY()), r.w - 2 * inset, std::max(1.f, std::round(s)) }, L.edge);
            continue;
        }
        bool lit = (int)i == hot || (int)i == open;
        if (lit && it.enabled) g.Fill({ r.x, r.y + s, r.w, r.h - 2 * s }, 9 * s, Mix(L.hover, L.accent, .2f));
        ARGB tc = !it.enabled ? L.dim : L.text;
        TextOpts o;
        g.Text(it.text, font, { r.x + 12 * s, r.y, r.w - 40 * s, r.h }, tc, o);
        if (it.checked) MenuCheck(g, r.R() - 24 * s, r.CY(), it.enabled ? L.accentText : L.dim, s);
        if (!it.sub.empty()) MenuChevron(g, r.R() - 16 * s, r.CY(), it.enabled ? L.sub : L.dim, s);
    }
}
