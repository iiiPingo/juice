// The widget and the Settings page. Sizes are in "logical" pixels (100% scale) times `scale`, so the same
// code is sharp at every Windows scale and every zoom step; every text is measured, never assumed to fit.
#include "view.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <memory>
#include <tuple>

using namespace gfx;

namespace {

// Fonts are made once per size: creating them on every paint would be the slowest part of a frame.
Font& F(bool bold, float px) {
    static std::map<std::pair<bool, int>, std::unique_ptr<Font>> cache;
    int key = (int)std::lround(px * 4);
    auto& slot = cache[{ bold, key }];
    if (!slot) slot.reset(new Font(bold, key / 4.f));
    return *slot;
}

std::wstring Pct(int v) { return v < 0 ? L"?" : std::to_wstring(v) + L"%"; }

ARGB ToneTint(const Look& L, Tone t) {
    switch (t) {
        case Tone::Low: return WithAlpha(L.low, L.light ? 40 : 46);
        case Tone::Warn: return WithAlpha(L.warn, L.light ? 40 : 40);
        case Tone::Charging: return WithAlpha(L.charge, L.light ? 40 : 42);
        case Tone::Stale: return L.light ? Argb(14, 0, 0, 0) : Argb(12, 255, 255, 255);
        default: return WithAlpha(L.accent, L.light ? 52 : 40);
    }
}

// The bar's two ends for a tone: the accent fades into its partner; warnings use their own colour.
void BarColors(const Look& L, Tone t, ARGB& left, ARGB& right) {
    ARGB white = Argb(255, 255, 255, 255);
    switch (t) {
        case Tone::Low: left = Mix(L.low, Argb(255, 0, 0, 0), 0.12f), right = Mix(L.low, white, 0.12f); return;
        case Tone::Warn: left = Mix(L.warn, Argb(255, 0, 0, 0), 0.10f), right = Mix(L.warn, white, 0.15f); return;
        case Tone::Charging: left = Mix(L.charge, Argb(255, 0, 0, 0), 0.10f), right = Mix(L.charge, white, 0.18f); return;
        case Tone::Stale: left = right = WithAlpha(L.stale, 150); return;
        default: left = Mix(L.accent, L.partner, 0.35f), right = Mix(L.accent, white, 0.18f); return;
    }
}

// A glyph drawn at whole pixels into its own small picture, then copied 1:1 (stays crisp at any scale).
// The small pictures are kept: drawing each glyph again for every frame of a glide was wasted work.
Image& KeptSymbol(int what, ARGB c, int s, void (*draw)(Image&, int, ARGB, int)) {
    static std::map<std::tuple<int, ARGB, int>, std::unique_ptr<Image>> kept;
    auto key = std::make_tuple(what, c, s);
    auto it = kept.find(key);
    if (it != kept.end()) return *it->second;
    if (kept.size() > 256) kept.clear();
    Image* img = new Image(s, s);
    draw(*img, what, c, s);
    kept[key].reset(img);
    return *img;
}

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

// ================================================================== widget

namespace {
const float kWPad = 8, kWGap = 6, kWRadius = 16, kTileRadius = 12;
float TileBase(bool names) { return names ? 54.f : 48.f; }
float TileHeight(const DevRow& r, bool names) { return TileBase(names) + (r.buds ? 24.f : 0.f); }
}  // namespace

void WidgetSize(const WidgetModel& m, float s, int& w, int& h) {
    float lw = m.showNames ? 288.f : 240.f;
    float lh = kWPad * 2;
    if (m.rows.empty()) lh += 48;
    for (size_t i = 0; i < m.rows.size(); i++) lh += TileHeight(m.rows[i], m.showNames) + (i ? kWGap : 0);
    w = (int)std::ceil(lw * s);
    h = (int)std::ceil(lh * s);
}

namespace {
// Draws the widget into img. base: everything but the level bars; bars: only the level bars. The bars sit
// on their own strip of each tile (nothing else overlaps them), so drawing them last changes no pixel.
void WidgetLayer(Image& img, const WidgetModel& m, const Look& L, float s, bool base, bool bars) {
    Paint g(img);
    RectF win{ 0, 0, (float)img.w, (float)img.h };
    float rad = kWRadius * s;
    if (base) {
        g.ClipRound(win, rad);
        g.Copy(CachedCanvas(img.w, img.h, L), 0, 0);
        g.NoClip();
        // lit outer edge: the window reads as a sheet of glass, not a flat box
        g.StrokeV(win.Inset(0.5f), rad - 0.5f, L.light ? Argb(255, 255, 255, 255) : Argb(46, 255, 255, 255),
                  L.light ? Argb(40, 0, 0, 0) : Argb(14, 255, 255, 255), 1.f);
    }

    float pad = kWPad * s, y = pad;
    float x0 = pad, x1 = img.w - pad;
    if (m.rows.empty()) {
        if (!base) return;
        RectF t{ x0, y, x1 - x0, 48 * s };
        PaintGlass(g, t, kTileRadius * s, L);
        TextOpts o;
        o.align = Align::Center;
        g.Text(m.anyKnown ? L"All devices are hidden" : L"Looking for your devices...", F(false, 12.5f * s), t.Inset(12 * s, 0), L.sub, o);
        return;
    }
    for (const DevRow& r : m.rows) {
        float th = TileHeight(r, m.showNames) * s, base_ = TileBase(m.showNames) * s;
        RectF tile{ x0, y, x1 - x0, th };
        if (base) PaintGlass(g, tile, kTileRadius * s, L);

        // the device's symbol on a small tinted chip
        float chip = 32 * s;
        RectF c{ tile.x + 8 * s, tile.y + (base_ - chip) / 2, chip, chip };
        if (base) {
            g.Fill(c, 10 * s, ToneTint(L, r.tone));
            float gs = 20 * s;
            Glyph(g, r.kind, r.stale ? L.stale : L.text, c.CX() - gs / 2, c.CY() - gs / 2, gs);
        }

        // percent in a fixed column so every bar lines up
        float pctW = 46 * s;
        RectF p{ tile.R() - 12 * s - pctW, tile.y, pctW, base_ };
        if (base) {
            TextOpts right;
            right.align = Align::Right;
            right.ellipsis = false;
            g.Text(Pct(r.percent), F(true, 15 * s), p, r.tone == Tone::Normal ? L.text : ToneColor(L, r.tone), right);
        }

        float bx0 = c.R() + 10 * s, bx1 = p.x - 8 * s;
        float ss = 13 * s;
        if (r.stale || r.charging) {
            if (base) Symbol(g, r.stale ? Sym::Moon : Sym::Bolt, r.stale ? L.stale : L.charge, bx1 - ss, tile.y + (base_ - ss) / 2, ss);
            bx1 -= ss + 6 * s;
        }
        float barH = (m.showNames ? 6 : 7) * s;
        float barY = m.showNames ? tile.y + 33 * s : tile.y + (base_ - barH) / 2;
        if (base && m.showNames)
            g.Text(r.name, F(false, 12.5f * s), { bx0, tile.y + 9 * s, bx1 - bx0, 18 * s }, r.stale ? L.dim : L.text);
        if (bars) {
            ARGB a, b;
            BarColors(L, r.tone, a, b);
            float lvl = r.shown >= 0 ? r.shown : (float)r.percent;
            PaintBar(g, { bx0, barY, std::max(barH, bx1 - bx0), barH }, std::max(0.f, lvl) / 100.f, b, a, L, r.tone != Tone::Stale);
        }

        if (base && r.buds) {
            struct Part {
                Sym sym;
                int v;
                bool chg;
            } parts[] = { { Sym::BudLeft, r.left, r.leftChg }, { Sym::BudRight, r.right, r.rightChg }, { Sym::Case, r.box, r.boxChg } };
            float rx0 = tile.x + 12 * s, colW = (tile.w - 24 * s) / 3;
            float rowTop = tile.y + base_ - 6 * s, rowH = 24 * s;
            float is = 14 * s, bs = 11 * s;
            ARGB pc = r.stale ? L.stale : L.sub;
            Font& f = F(false, 11.5f * s);
            for (int i = 0; i < 3; i++) {
                float cx = rx0 + colW * i;
                Symbol(g, parts[i].sym, pc, cx, rowTop + (rowH - is) / 2, is);
                std::wstring t = Pct(parts[i].v);
                TextOpts o;
                o.ellipsis = false;
                RectF tr{ cx + is + 4 * s, rowTop, colW - is - 4 * s, rowH };
                g.Text(t, f, tr, pc, o);
                if (parts[i].chg) Symbol(g, Sym::Bolt, L.charge, tr.x + Measure(t, f).w + 2 * s, rowTop + (rowH - bs) / 2, bs);
            }
        }
        y += th + kWGap * s;
    }
}

bool SameRow(const DevRow& a, const DevRow& b) {
    // everything the base picture shows (the glide position, shown, is drawn on top every frame)
    return a.key == b.key && a.name == b.name && a.kind == b.kind && a.percent == b.percent && a.charging == b.charging &&
           a.stale == b.stale && a.buds == b.buds && a.left == b.left && a.right == b.right && a.box == b.box &&
           a.leftChg == b.leftChg && a.rightChg == b.rightChg && a.boxChg == b.boxChg && a.tone == b.tone;
}

// The widget without its bars, kept between frames: while the bars glide (about 25 frames after each new
// reading) only the bars are drawn, onto a copy of this.
struct WidgetBase {
    std::unique_ptr<Image> img;
    std::vector<DevRow> rows;
    bool names = false, anyKnown = false;
    ThemeMode mode = ThemeMode::Dark;
    ARGB accent = 0;
    float scale = 0;
    bool Matches(const WidgetModel& m, const Look& L, float s, int w, int h) const {
        if (!img || img->w != w || img->h != h || scale != s || mode != L.mode || accent != L.accent) return false;
        if (names != m.showNames || anyKnown != m.anyKnown || rows.size() != m.rows.size()) return false;
        for (size_t i = 0; i < rows.size(); i++)
            if (!SameRow(rows[i], m.rows[i])) return false;
        return true;
    }
} g_widgetBase;

}  // namespace

void PaintWidget(Image& img, const WidgetModel& m, const Look& L, float s) {
    WidgetBase& b = g_widgetBase;
    if (!b.Matches(m, L, s, img.w, img.h)) {
        b.img.reset(new Image(img.w, img.h));
        WidgetLayer(*b.img, m, L, s, true, false);
        b.rows = m.rows;
        b.names = m.showNames;
        b.anyKnown = m.anyKnown;
        b.mode = L.mode;
        b.accent = L.accent;
        b.scale = s;
    }
    for (int y = 0; y < img.h; y++) memcpy((uint8_t*)img.px + (size_t)y * img.stride, (uint8_t*)b.img->px + (size_t)y * b.img->stride, (size_t)img.w * 4);
    WidgetLayer(img, m, L, s, false, true);
}

// ================================================================== Settings page

namespace {

struct Ctx {
    const PanelModel& m;
    const Look& L;
    float s;
    Paint* g;          // null while measuring
    std::vector<Hit>* hits;
    PanelVisual& v;
    bool record;       // add hits on this pass
    float H(const std::wstring& tag) const {
        auto it = v.hover.find(tag);
        return it == v.hover.end() ? 0.f : it->second;
    }
    void Add(const std::wstring& tag, const RectF& r, float radius, bool focusable = true) {
        if (record && hits) hits->push_back({ tag, r, radius, focusable });
    }
    void Ring(const std::wstring& tag, const RectF& r, float radius) {
        if (g && v.keyboard && v.focused == tag) PaintRing(*g, r, radius, L, s);
    }
};

const float kCardPadX = 18, kCardPadY = 14, kRowMin = 50, kGap = 14;

// How much width a row's text needs beside its control: a bare label just its own width, a label with a
// hint enough for the hint to wrap into a readable column.
float LabelRoom(const std::wstring& label, const std::wstring& hint, float w, float s) {
    float lw = Measure(label, F(false, 13.5f * s)).w;
    return hint.empty() ? lw + 8 * s : std::max(150 * s, std::min(w * 0.45f, lw));
}

// Label (and wrapped hint) on the left, a control on the right; the control drops under the label when the
// row is too narrow for both. Returns the row height.
template <class Control>
float Row(Ctx& c, float x, float y, float w, const std::wstring& label, const std::wstring& hint, float ctrlW, float ctrlH, Control ctrl, bool first) {
    float s = c.s;
    Font& lf = F(false, 13.5f * s);
    Font& hf = F(false, 12 * s);
    float gap = 16 * s;
    // a switch never drops under its text (the text wraps instead), so every switch stays on the right edge
    bool stacked = ctrlW > 60 * s && (w - ctrlW - gap) < LabelRoom(label, hint, w, s);
    float textW = stacked || ctrlW <= 0 ? w : w - ctrlW - gap;
    float lh = Measure(label, lf, textW).h;
    float hh = hint.empty() ? 0 : Measure(hint, hf, textW).h + 2 * s;
    float textH = lh + hh;
    float h = stacked ? 12 * s + textH + 10 * s + ctrlH + 12 * s : std::max(kRowMin * s, textH + 24 * s);
    if (c.g) {
        if (!first) c.g->FillRect({ x, y, w, 1 }, c.L.hairline);
        float ty = stacked ? y + 12 * s : y + (h - textH) / 2;
        // The label block is centred by its letters, not by the font's line box: Lexend's box on Windows has
        // a deep descent, which pushed every label below its switch.
        if (!stacked) ty -= lf.capMid - Measure(L"H", lf).h / 2;
        TextOpts o;
        o.wrap = true;
        o.vcenter = false;
        c.g->Text(label, lf, { x, ty, textW, lh + 2 * s }, c.L.text, o);
        if (!hint.empty()) c.g->Text(hint, hf, { x, ty + lh + 2 * s, textW, hh + 2 * s }, c.L.sub, o);
    }
    if (ctrlW > 0) {
        // Stacked: a wide control (a row of choices) spans the row, so both of its ends line up with the
        // card's edges like every other row; a small one (a switch) keeps its size.
        float sw = ctrlW > 60 * s ? w : ctrlW;
        RectF r = stacked ? RectF{ x, y + 12 * s + textH + 10 * s, sw, ctrlH } : RectF{ x + w - ctrlW, y + (h - ctrlH) / 2, ctrlW, ctrlH };
        ctrl(r);
    }
    return h;
}

void Toggle(Ctx& c, const std::wstring& tag, bool on, const RectF& r) {
    float t = on ? 1.f : 0.f;
    auto it = c.v.toggle.find(tag);
    if (it != c.v.toggle.end()) t = it->second;
    if (c.g) PaintToggle(*c.g, r, t, c.H(tag), c.L);
    c.Ring(tag, r, r.h / 2);
    c.Add(tag, r, r.h / 2);
}

// Segmented choice: each option's text measured, the chosen one raised with an accent underline.
float SegWidth(Ctx& c, const std::vector<std::wstring>& opts) {
    float w = 4 * c.s;
    for (auto& o : opts) w += Measure(o, F(false, 12.5f * c.s)).w + 24 * c.s;
    return w;
}

void Segmented(Ctx& c, const std::wstring& tagBase, const std::vector<std::wstring>& opts, int sel, RectF r) {
    float s = c.s;
    Font& f = F(false, 12.5f * s);
    std::vector<float> ws;
    float total = 0;
    for (auto& o : opts) {
        ws.push_back(Measure(o, f).w + 24 * s);
        total += ws.back();
    }
    float inner = r.w - 4 * s;
    float k = total > 0 ? inner / total : 1;   // stretched to fill a stacked row, squeezed when tight
    if (c.g) {
        c.g->Fill(r, 10 * s, c.L.light ? Argb(14, 0, 0, 0) : Argb(20, 255, 255, 255));
        c.g->Stroke(r.Inset(0.5f), 10 * s - 0.5f, c.L.hairline, 1);
    }
    float x = r.x + 2 * s;
    for (size_t i = 0; i < opts.size(); i++) {
        RectF seg{ x, r.y + 2 * s, ws[i] * k, r.h - 4 * s };
        std::wstring tag = tagBase + L":" + std::to_wstring(i);
        bool on = (int)i == sel;
        if (c.g) {
            float hv = c.H(tag);
            if (on) {
                c.g->Fill(seg, 8 * s, c.L.light ? Argb(255, 255, 255, 255) : Argb(34, 255, 255, 255));
                if (c.L.light) c.g->Stroke(seg.Inset(0.5f), 8 * s - 0.5f, Argb(26, 0, 0, 0), 1);
                float uw = std::min(seg.w - 16 * s, 22 * s);
                c.g->Fill({ seg.CX() - uw / 2, seg.B() - 4 * s, uw, 2 * s }, s, c.L.accent);
            } else if (hv > 0) {
                c.g->Fill(seg, 8 * s, c.L.light ? Argb((int)(12 * hv), 0, 0, 0) : Argb((int)(14 * hv), 255, 255, 255));
            }
            TextOpts o;
            o.align = Align::Center;
            c.g->Text(opts[i], f, { seg.x + 4 * s, seg.y, seg.w - 8 * s, seg.h - (on ? 2 * s : 0) }, on ? c.L.text : c.L.sub, o);
        }
        c.Ring(tag, seg, 8 * s);
        c.Add(tag, seg, 8 * s);
        x += seg.w;
    }
}

float ButtonWidth(Ctx& c, const std::wstring& text) { return Measure(text, F(false, 12.5f * c.s)).w + 28 * c.s; }

void Button(Ctx& c, const std::wstring& tag, const std::wstring& text, const RectF& r, bool danger = false, bool accent = false) {
    float s = c.s;
    if (c.g) {
        float hv = c.H(tag);
        bool down = c.v.pressed == tag;
        if (accent) {
            ARGB a = c.L.accent, b = Mix(c.L.accent, c.L.partner, 0.35f);
            if (hv > 0) a = Mix(a, Argb(255, 255, 255, 255), 0.12f * hv);
            c.g->FillH(r, r.h / 2, b, a);
        } else {
            c.g->Fill(r, r.h / 2, Mix(c.L.btn, c.L.btnHover, std::min(1.f, hv + (down ? 0.6f : 0))));
            c.g->Stroke(r.Inset(0.5f), r.h / 2 - 0.5f, c.L.hairline, 1);
        }
        TextOpts o;
        o.align = Align::Center;
        c.g->Text(text, F(false, 12.5f * s), r.Inset(6 * s, 0), accent ? c.L.ink : danger ? c.L.red : c.L.text, o);
    }
    c.Ring(tag, r, r.h / 2);
    c.Add(tag, r, r.h / 2);
}

// A card: measured first (no painting), then its glass, then its content painted on top.
template <class Content>
float Card(Ctx& c, float x, float& y, float w, const std::wstring& title, Content content) {
    float s = c.s;
    Paint* g = c.g;
    bool rec = c.record;
    c.g = nullptr;
    c.record = false;
    float inner = content(x + kCardPadX * s, y, w - 2 * kCardPadX * s, true);
    c.g = g;
    c.record = rec;
    float titleH = title.empty() ? 0 : 34 * s;
    float h = kCardPadY * s + titleH + inner + 4 * s;
    if (g) {
        PaintGlass(*g, { x, y, w, h }, 14 * s, c.L);
        if (!title.empty()) {
            TextOpts o;
            g->Text(title, F(true, 14 * s), { x + kCardPadX * s, y + kCardPadY * s, w - 2 * kCardPadX * s, 24 * s }, c.L.text, o);
        }
    }
    content(x + kCardPadX * s, y + kCardPadY * s + titleH, w - 2 * kCardPadX * s, false);
    y += h + kGap * s;
    return h;
}

// A plus drawn from two strokes, exactly on the centre of r (a typed "+" sits off-centre in most fonts).
void Plus(Paint& g, const RectF& r, ARGB c, float arm, float width) {
    float cx = r.CX(), cy = r.CY();
    g.Line(cx - arm, cy, cx + arm, cy, c, width, true);
    g.Line(cx, cy - arm, cx, cy + arm, c, width, true);
}

// A small picture of a theme for its card: the page with its glow, a glass card with two lines of "text",
// a level bar and an accent pill. Kept per size, theme and accent.
Image& ThemePreview(int w, int h, ThemeMode mode, ARGB accent, float s) {
    struct Slot {
        int w, h, mode;
        ARGB accent;
        std::unique_ptr<Image> img;
    };
    static std::vector<Slot> cache;
    for (auto& c : cache)
        if (c.w == w && c.h == h && c.mode == (int)mode && c.accent == accent) return *c.img;
    if (cache.size() >= 6) cache.erase(cache.begin());
    Look L = MakeLook(mode, accent);
    std::unique_ptr<Image> img(new Image(w, h));
    PaintCanvas(*img, L);
    {
        Paint g(*img);
        RectF card{ w * 0.30f, h * 0.17f, w * 0.62f, h * 0.66f };
        PaintGlass(g, card, 6 * s, L);
        float lx = card.x + card.w * 0.1f;
        g.Fill({ lx, card.y + card.h * 0.17f, card.w * 0.58f, 3 * s }, 1.5f * s, L.text);
        g.Fill({ lx, card.y + card.h * 0.32f, card.w * 0.40f, 2.5f * s }, 1.25f * s, L.sub);
        PaintBar(g, { lx, card.y + card.h * 0.52f, card.w * 0.8f, 4 * s }, 0.68f, Mix(L.accent, Argb(255, 255, 255, 255), 0.18f),
                 Mix(L.accent, L.partner, 0.35f), L, true);
        float pw = card.w * 0.24f, ph = 7 * s;
        g.FillH({ card.R() - card.w * 0.1f - pw, card.B() - card.h * 0.13f - ph, pw, ph }, ph / 2, Mix(L.accent, L.partner, 0.35f), L.accent);
        // the widget, small, on the left
        RectF wdg{ w * 0.08f, h * 0.30f, w * 0.15f, h * 0.40f };
        PaintGlass(g, wdg, 4 * s, L);
        for (int i = 0; i < 3; i++)
            g.Fill({ wdg.x + wdg.w * 0.18f, wdg.y + wdg.h * (0.22f + i * 0.24f), wdg.w * 0.64f, 2.5f * s }, 1.25f * s,
                   i == 1 ? L.warn : Mix(L.accent, L.partner, 0.2f));
    }
    cache.push_back({ w, h, (int)mode, accent, std::move(img) });
    return *cache.back().img;
}

const ThemeMode kThemeOrder[3] = { ThemeMode::Oled, ThemeMode::Dark, ThemeMode::Light };
const wchar_t* kThemeLabel[3] = { L"OLED", L"Dark", L"Light" };

float ThemeCardsHeight(float w, float s) {
    float cardW = (w - 2 * 10 * s) / 3;
    return 8 * s + std::round((cardW - 16 * s) * 0.52f) + 32 * s;
}

// Three cards, one per theme, each showing what it looks like (Fizz's theme picker).
void ThemeCards(Ctx& c, const RectF& r) {
    float s = c.s, gap = 10 * s;
    float cardW = (r.w - 2 * gap) / 3;
    for (int i = 0; i < 3; i++) {
        ThemeMode mode = kThemeOrder[i];
        RectF card{ r.x + i * (cardW + gap), r.y, cardW, r.h };
        std::wstring tag = L"theme:" + std::to_wstring((int)mode);
        bool on = c.m.theme == mode;
        if (c.g) {
            float hv = c.H(tag);
            PaintGlass(*c.g, card, 12 * s, c.L, hv, on);
            if (on) {
                c.g->Fill(card, 12 * s, WithAlpha(c.L.accent, c.L.light ? 34 : 30));
                c.g->Stroke(card.Inset(0.75f * s), 12 * s - 0.75f * s, c.L.accent, 1.5f * s);
            }
            RectF p{ card.x + 8 * s, card.y + 8 * s, card.w - 16 * s, std::round((card.w - 16 * s) * 0.52f) };
            int pw = std::max(8, (int)std::lround(p.w)), ph = std::max(6, (int)std::lround(p.h));
            p.x = std::round(p.x), p.y = std::round(p.y), p.w = (float)pw, p.h = (float)ph;
            c.g->ClipRound(p, 7 * s);
            c.g->Copy(ThemePreview(pw, ph, mode, c.m.accent, s), p.x, p.y);
            c.g->NoClip();
            c.g->Stroke(p.Inset(0.5f), 7 * s - 0.5f, c.L.light ? Argb(30, 0, 0, 0) : Argb(30, 255, 255, 255), 1);
            RectF name{ card.x + 12 * s, p.B(), card.w - 24 * s - (on ? 12 * s : 0), card.B() - p.B() };
            c.g->Text(kThemeLabel[i], F(false, 12.5f * s), name, on ? c.L.text : c.L.sub);
            if (on) {
                float d = 6 * s;
                c.g->FillEllipse({ card.R() - 12 * s - d, name.CY() - d / 2, d, d }, c.L.accent);
            }
        }
        c.Ring(tag, card, 12 * s);
        c.Add(tag, card, 12 * s);
    }
}

std::wstring DeviceLine(const DevRow& d) {
    if (!d.present) return L"Not connected";
    std::wstring t;
    if (d.stale) t = d.seen.empty() ? L"Asleep" : L"Asleep, " + d.seen;
    else if (d.charging) t = L"Charging";
    else t = d.via;
    if (d.hidden) t = t.empty() ? L"Hidden" : L"Hidden. " + t;
    if (d.renamed && !d.original.empty()) t += (t.empty() ? L"" : L". ") + std::wstring(L"Was ") + d.original;
    return t;
}

}  // namespace

float PanelPage(const PanelModel& m, const Look& L, float width, float s, Paint* g, std::vector<Hit>* hits, PanelVisual& v) {
    Ctx c{ m, L, s, g, hits, v, true };
    float side = 20 * s;
    float colW = std::min(width - 2 * side, 560 * s);
    float x = (width - colW) / 2;
    float y = 22 * s;

    // header: logo, name, what it does
    {
        float lg = 44 * s;
        if (g) {
            DrawLogo(*g, { x + 2 * s, y, lg, lg }, L);
            TextOpts o;
            o.vcenter = false;
            g->Text(L"Juice", F(true, 22 * s), { x + lg + 16 * s, y - 1 * s, colW - lg - 16 * s, 30 * s }, L.text, o);
            g->Text(L"Battery levels for your wireless devices", F(false, 12.5f * s), { x + lg + 16 * s, y + 27 * s, colW - lg - 16 * s, 18 * s }, L.sub, o);
        }
        y += lg + 20 * s;
    }

    // Devices
    Card(c, x, y, colW, L"Devices", [&](float cx, float cy, float cw, bool) {
        float yy = cy;
        if (m.devices.empty()) {
            if (c.g) c.g->Text(L"Looking for your devices... They show up here within a minute.", F(false, 12.5f * s), { cx, yy, cw, 36 * s }, L.sub);
            return 40 * s;
        }
        bool narrow = cw < 400 * s;
        for (size_t i = 0; i < m.devices.size(); i++) {
            const DevRow& d = m.devices[i];
            bool editing = m.editing == d.key;
            float rowH = (narrow ? 96 : 62) * s;
            if (c.g && i) c.g->FillRect({ cx, yy, cw, 1 }, L.hairline);
            float top = yy + 1 * s, lineH = 60 * s;
            float chip = 36 * s;
            RectF ch{ cx, top + (lineH - chip) / 2, chip, chip };
            bool quiet = d.hidden || !d.present || d.stale;
            if (c.g) {
                c.g->Fill(ch, 11 * s, ToneTint(L, d.present && !d.hidden ? d.tone : Tone::Stale));
                float gs = 22 * s;
                Glyph(*c.g, d.kind, quiet ? L.dim : L.text, ch.CX() - gs / 2, ch.CY() - gs / 2, gs);
            }
            // buttons: Rename + Hide/Show, or Save + Cancel while renaming
            std::wstring b1 = editing ? L"Save" : L"Rename", b2 = editing ? L"Cancel" : d.hidden ? L"Show" : L"Hide";
            float w1 = ButtonWidth(c, b1), w2 = ButtonWidth(c, b2), bh = 30 * s;
            float pctW = d.present && d.percent >= 0 ? Measure(L"100%", F(true, 15 * s)).w + 6 * s : 0;
            float textX = ch.R() + 12 * s;
            float rightEdge = narrow ? cx + cw : cx + cw - w1 - w2 - 8 * s - 14 * s;
            float textR = rightEdge - pctW - (pctW > 0 ? 10 * s : 0);
            RectF nameR{ textX, top + 11 * s, std::max(10 * s, textR - textX), 20 * s };
            RectF subR{ textX, top + 32 * s, std::max(10 * s, textR - textX), 17 * s };
            if (editing) {
                RectF field{ textX, top + (lineH - 32 * s) / 2, std::max(60 * s, textR - textX + pctW), 32 * s };
                v.editBox = field;
                if (c.g) {
                    c.g->Fill(field, 9 * s, L.field);
                    c.g->Stroke(field.Inset(0.5f), 9 * s - 0.5f, L.accent, 1.5f * s);
                }
            } else if (c.g) {
                c.g->Text(d.name, F(false, 14 * s), nameR, quiet ? L.dim : L.text);
                c.g->Text(DeviceLine(d), F(false, 12 * s), subR, L.sub);
                if (pctW > 0) {
                    TextOpts o;
                    o.align = Align::Right;
                    o.ellipsis = false;
                    c.g->Text(Pct(d.percent), F(true, 15 * s), { rightEdge - pctW, top, pctW, lineH }, d.tone == Tone::Normal ? L.text : ToneColor(L, d.tone), o);
                }
            }
            float by = narrow ? top + lineH + 0 * s : top + (lineH - bh) / 2;
            float bx = narrow ? textX : cx + cw - w1 - w2 - 8 * s;
            Button(c, (editing ? L"save:" : L"rename:") + d.key, b1, { bx, by, w1, bh }, false, editing);
            Button(c, (editing ? L"cancel:" : d.hidden ? L"show:" : L"hide:") + d.key, b2, { bx + w1 + 8 * s, by, w2, bh });
            yy += rowH;
        }
        if (!m.editing.empty()) {
            const wchar_t* hint = L"Leave the name empty to use the device's own name. Enter saves, Esc cancels.";
            Font& hf = F(false, 12 * s);
            float hh = Measure(hint, hf, cw).h + 6 * s;
            TextOpts ho;
            ho.wrap = true;
            ho.vcenter = false;
            if (c.g) c.g->Text(hint, hf, { cx, yy, cw, hh }, L.dim, ho);
            yy += hh + 4 * s;
        }
        return yy - cy + 4 * s;
    });

    // Widget
    Card(c, x, y, colW, L"Widget", [&](float cx, float cy, float cw, bool) {
        float yy = cy, tw = 40 * s, th = 22 * s;
        yy += Row(c, cx, yy, cw, L"Show the widget", L"A small window with every battery. Drag it anywhere, double-click to refresh.", tw, th,
                  [&](RectF r) { Toggle(c, L"widget", m.widget, r); }, true);
        yy += Row(c, cx, yy, cw, L"Keep it on top", L"Stays above other windows.", tw, th, [&](RectF r) { Toggle(c, L"ontop", m.onTop, r); }, false);
        yy += Row(c, cx, yy, cw, L"Show device names", L"", tw, th, [&](RectF r) { Toggle(c, L"names", m.names, r); }, false);
        return yy - cy;
    });

    // Look
    Card(c, x, y, colW, L"Look", [&](float cx, float cy, float cw, bool) {
        float yy = cy;
        yy += Row(c, cx, yy, cw, L"Theme", L"This window, the widget and the tray menu.", cw, ThemeCardsHeight(cw, s),
                  [&](RectF r) { ThemeCards(c, r); }, true);
        // Echoa's accent row: a 36 px cell per colour, the swatch grows on hover and sinks when pressed, a ring
        // shows the chosen one (and, fainter, the one under the mouse). The "+" cell (custom colour) is last.
        // On the label's line when it fits, ending at the card's right inset like every other control.
        {
            const auto& presets = AccentPresets();
            int n = (int)presets.size() + 1;
            float cell = 36 * s;
            float inlineW = n * cell;
            // the same test Row() makes, so both agree on whether the swatches share the label's line
            bool inl = cw - inlineW - 16 * s >= LabelRoom(L"Accent colour", L"", cw, s);
            int perLine = n;
            if (!inl && cw / n < 30 * s) perLine = (n + 1) / 2;   // very narrow: two lines
            float cw2 = inl ? cell : cw / perLine;   // stacked: the cells share the row, so both ends meet the card's edges
            int lines = (n + perLine - 1) / perLine;
            float rowW = inl ? inlineW : cw;
            float rowH = lines * std::max(std::min(cw2, cell), 30 * s);
            int sel = PresetIndex(m.accent);
            yy += Row(c, cx, yy, cw, L"Accent colour", L"", rowW, rowH, [&](RectF r) {
                float k = std::min(1.f, cw2 / cell);
                float lineH = rowH / lines;
                for (int i = 0; i < n; i++) {
                    int line = i / perLine, col = i % perLine;
                    // inline: right-aligned; stacked: from the left edge
                    float x0 = inl ? r.R() - n * cw2 : r.x;
                    RectF e{ x0 + col * cw2, r.y + line * lineH, cw2, lineH };
                    bool custom = i == n - 1;
                    std::wstring tag = L"accent:" + std::to_wstring(i);
                    bool on = custom ? sel < 0 : i == sel;
                    if (c.g) {
                        float hv = c.H(tag), pr = c.v.pressed == tag ? 1.f : 0.f;
                        float cxp = e.CX(), cyp = e.CY() + pr * 0.7f * s;
                        float appear = std::max(on ? 1.f : 0.f, hv * 0.75f);
                        if (appear > 0.02f) {
                            float outer = (13.6f + 1.8f * appear - 0.5f * pr) * s * k, rw = 1.8f * s * k;
                            ARGB rc = WithAlpha(on ? L.text : Mix(L.border | 0xFF000000u, L.text, 0.35f), (int)std::lround(255 * appear));
                            float rr = outer - rw / 2;
                            c.g->StrokeEllipse({ cxp - rr, cyp - rr, 2 * rr, 2 * rr }, rc, rw);
                        }
                        float sr = (10.8f + 1.2f * hv - 0.8f * pr) * s * k;
                        RectF d{ cxp - sr, cyp - sr, 2 * sr, 2 * sr };
                        if (custom && !on) {
                            c.g->FillEllipse(d, Mix(L.light ? Argb(18, 0, 0, 0) : Argb(26, 255, 255, 255), L.light ? Argb(34, 0, 0, 0) : Argb(48, 255, 255, 255), hv));
                            c.g->StrokeEllipse(d.Inset(0.5f), L.light ? Argb(36, 0, 0, 0) : Argb(40, 255, 255, 255), 1);
                            Plus(*c.g, d, hv > 0.5f ? L.text : L.sub, 4.2f * s * k, 1.5f * s * std::max(0.8f, k));
                        } else {
                            ARGB col = custom ? m.accent : presets[i].color;
                            ARGB top = Mix(col, Argb(255, 255, 255, 255), 0.20f + 0.10f * hv - 0.08f * pr);
                            ARGB bottom = Mix(col, Argb(255, 0, 0, 0), 0.06f - 0.04f * hv + 0.06f * pr);
                            c.g->FillV(d, sr, top, bottom);
                            c.g->StrokeV(d.Inset(0.5f), std::max(1.f, sr - 0.5f), Argb((int)std::lround(110 * (1 - 0.4f * pr)), 255, 255, 255), Argb(0, 255, 255, 255), 1);
                            if (custom) {   // the custom colour keeps a small plus, so it still reads as "pick another"
                                bool lightInk = Contrast(Over(Argb(255, 0, 0, 0), col), Argb(255, 255, 255, 255)) > 2.2f;
                                Plus(*c.g, d, lightInk ? Argb(230, 255, 255, 255) : Argb(220, 20, 20, 24), 3.6f * s * k, 1.4f * s * std::max(0.8f, k));
                            }
                        }
                    }
                    RectF ringBox{ e.CX() - 15 * s * k, e.CY() - 15 * s * k, 30 * s * k, 30 * s * k };
                    c.Ring(tag, ringBox, ringBox.w / 2);
                    c.Add(tag, e, std::min(e.w, e.h) / 2);
                }
            }, false);
        }
        std::vector<std::wstring> zooms;
        int zsel = 2;
        for (size_t i = 0; i < ZoomSteps().size(); i++) {
            zooms.push_back(std::to_wstring(ZoomSteps()[i]) + L"%");
            if (ZoomSteps()[i] == m.zoom) zsel = (int)i;
        }
        yy += Row(c, cx, yy, cw, L"Zoom", L"Size of the widget and this window. Ctrl + mouse wheel works too.", SegWidth(c, zooms), 32 * s,
                  [&](RectF r) { Segmented(c, L"zoom", zooms, zsel, r); }, false);
        yy += Row(c, cx, yy, cw, L"Smooth animations", L"Bars and switches glide. Off makes every change instant.", 40 * s, 22 * s,
                  [&](RectF r) { Toggle(c, L"smooth", m.smooth, r); }, false);
        float nh = Measure(L"Minibar's Apply to all apps sets the theme and accent here too.", F(false, 12 * s), cw).h + 12 * s;
        if (c.g) {
            c.g->FillRect({ cx, yy, cw, 1 }, L.hairline);
            TextOpts o;
            o.wrap = true;
            o.vcenter = false;
            c.g->Text(L"Minibar's Apply to all apps sets the theme and accent here too.", F(false, 12 * s), { cx, yy + 10 * s, cw, nh }, L.dim, o);
        }
        yy += nh + 6 * s;
        return yy - cy;
    });

    // Taskbar
    Card(c, x, y, colW, L"Taskbar", [&](float cx, float cy, float cw, bool) {
        float yy = cy;
        std::vector<std::wstring> styles = { L"Symbol and ring", L"Number" };
        yy += Row(c, cx, yy, cw, L"Taskbar icons", L"", SegWidth(c, styles), 32 * s, [&](RectF r) { Segmented(c, L"style", styles, m.iconStyle, r); }, true);
        std::vector<std::wstring> alerts;
        int asel = 3;
        const int steps[] = { 0, 10, 15, 20, 25, 30 };
        for (int i = 0; i < 6; i++) {
            alerts.push_back(AlertLabel(steps[i]));
            if (steps[i] == m.alertAt) asel = i;
        }
        yy += Row(c, cx, yy, cw, L"Low-battery alert", L"A notification once a device drops to this level.", SegWidth(c, alerts), 32 * s,
                  [&](RectF r) { Segmented(c, L"alert", alerts, asel, r); }, false);
        return yy - cy;
    });

    // General
    Card(c, x, y, colW, L"General", [&](float cx, float cy, float cw, bool) {
        float yy = cy;
        yy += Row(c, cx, yy, cw, L"Start with Windows", L"", 40 * s, 22 * s, [&](RectF r) { Toggle(c, L"autostart", m.autostart, r); }, true);
        float bh = 30 * s;
        std::wstring t1 = L"Refresh now", t2 = L"Diagnostics", t3 = L"Exit Juice";
        float w1 = ButtonWidth(c, t1), w2 = ButtonWidth(c, t2), w3 = ButtonWidth(c, t3);
        bool wrap = w1 + w2 + w3 + 16 * s > cw;
        float rowH = (wrap ? 2 * bh + 8 * s : bh) + 26 * s;
        if (c.g) c.g->FillRect({ cx, yy, cw, 1 }, L.hairline);
        float by = yy + 13 * s;
        Button(c, L"refresh", t1, { cx, by, w1, bh });
        Button(c, L"diag", t2, { cx + w1 + 8 * s, by, w2, bh });
        Button(c, L"exit", t3, wrap ? RectF{ cx, by + bh + 8 * s, w3, bh } : RectF{ cx + cw - w3, by, w3, bh }, true);
        yy += rowH;
        return yy - cy;
    });

    if (g) {
        TextOpts o;
        o.align = Align::Center;
        g->Text(L"Juice " + m.version, F(false, 11.5f * s), { x, y - 4 * s, colW, 18 * s }, L.dim, o);
    }
    y += 26 * s;
    return y;
}

RectF ScrollThumb(float viewW, float viewH, float contentH, float scrollY, float s) {
    if (contentH <= viewH + 0.5f) return {};
    float track = viewH - 12 * s;
    float th = std::max(36 * s, track * viewH / contentH);
    float maxScroll = contentH - viewH;
    float t = maxScroll > 0 ? std::max(0.f, std::min(1.f, scrollY / maxScroll)) : 0;
    return { viewW - 9 * s, 6 * s + (track - th) * t, 6 * s, th };
}

std::wstring CustomAccentTag() { return L"accent:" + std::to_wstring(AccentPresets().size()); }

namespace {
// The custom colour sheet, centred in the window (not the page) and drawn over a dimmed page.
// Hits and boxes are stored in content coordinates (viewport + scroll), like everything else.
void PaintPicker(Paint& g, const PanelModel& m, const Look& L, float s0, float vw, float vh, std::vector<Hit>& hits, PanelVisual& v) {
    const float dwL = 360, dhL = 420;
    float s = std::min(s0, std::min((vw - 24) / dwL, (vh - 24) / dhL));
    s = std::max(s, 0.5f);
    float dw = dwL * s, dh = dhL * s;
    RectF d{ std::round((vw - dw) / 2), std::round((vh - dh) / 2), std::round(dw), std::round(dh) };
    float oy = v.scrollY;
    auto add = [&](const std::wstring& tag, RectF r, float rad, bool focusable = true) {
        r.y += oy;
        hits.push_back({ tag, r, rad, focusable });
    };
    auto ring = [&](const std::wstring& tag, const RectF& r, float rad) {
        if (v.keyboard && v.focused == tag) PaintRing(g, r, rad, L, s);
    };
    auto hover = [&](const std::wstring& tag) {
        auto it = v.hover.find(tag);
        return it == v.hover.end() ? 0.f : it->second;
    };
    // dim the page, then the sheet: its own page picture, a soft shadow and a lit edge
    g.FillRect({ 0, 0, vw, vh }, L.light ? Argb(90, 20, 18, 24) : Argb(140, 0, 0, 0));
    add(L"pick:back", { 0, 0, vw, vh }, 0, false);
    float rad = 16 * s;
    for (int i = 4; i >= 1; i--) g.Fill({ d.x - i * 3 * s, d.y - i * 3 * s + 6 * s, d.w + i * 6 * s, d.h + i * 6 * s }, rad + i * 3 * s, Argb(10, 0, 0, 0));
    g.ClipRound(d, rad);
    g.Copy(CachedCanvas((int)d.w, (int)d.h, L), d.x, d.y);
    g.NoClip();
    g.StrokeV(d.Inset(0.5f), rad - 0.5f, L.light ? Argb(255, 255, 255, 255) : Argb(50, 255, 255, 255), L.light ? Argb(50, 0, 0, 0) : Argb(16, 255, 255, 255), 1);
    add(L"pick:sheet", d, rad, false);

    float pad = 18 * s, x = d.x + pad, w = d.w - 2 * pad;
    TextOpts title;
    g.Text(L"Accent colour", F(true, 15 * s), { x, d.y + 14 * s, w, 26 * s }, L.text, title);

    // saturation (left to right) and brightness (top to bottom) for the chosen hue
    float hueW = 32 * s, gap = 16 * s;
    RectF sv{ x, d.y + 52 * s, w - hueW - gap, 200 * s };
    RectF hue{ sv.R() + gap, sv.y, hueW, sv.h };
    float r10 = 10 * s;
    g.Fill(sv, r10, HsvToRgb(m.pick.hue, 1, 1));
    g.FillH(sv, r10, Argb(255, 255, 255, 255), Argb(0, 255, 255, 255));
    g.FillV(sv, r10, Argb(0, 0, 0, 0), Argb(255, 0, 0, 0));
    g.Stroke(sv.Inset(0.5f), r10 - 0.5f, L.light ? Argb(40, 0, 0, 0) : Argb(40, 255, 255, 255), 1);
    {
        float mx = sv.x + m.pick.sat * sv.w, my = sv.y + (1 - m.pick.val) * sv.h, mr = 7 * s;
        g.StrokeEllipse({ mx - mr - 1, my - mr - 1, 2 * mr + 2, 2 * mr + 2 }, Argb(110, 0, 0, 0), 1.2f * s);
        g.StrokeEllipse({ mx - mr, my - mr, 2 * mr, 2 * mr }, Argb(255, 255, 255, 255), 2 * s);
    }
    ring(L"pick:sv", sv, r10);
    add(L"pick:sv", sv, r10);
    v.pickSV = { sv.x, sv.y + oy, sv.w, sv.h };

    // the hue strip: red at the top, round the wheel, red again at the bottom
    g.ClipRound(hue, r10);
    const float stops[7] = { 0, 60, 120, 180, 240, 300, 360 };
    for (int i = 0; i < 6; i++) {
        float y0 = hue.y + hue.h * i / 6, y1 = hue.y + hue.h * (i + 1) / 6;
        g.FillV({ hue.x, std::floor(y0), hue.w, std::ceil(y1) - std::floor(y0) + (i < 5 ? 1.f : 0.f) }, 0, HsvToRgb(stops[i], 1, 1), HsvToRgb(stops[i + 1], 1, 1));
    }
    g.NoClip();
    g.Stroke(hue.Inset(0.5f), r10 - 0.5f, L.light ? Argb(40, 0, 0, 0) : Argb(40, 255, 255, 255), 1);
    {
        float hy = hue.y + m.pick.hue / 360.f * hue.h, kh = 8 * s;
        RectF knob{ hue.x - 3 * s, std::max(hue.y - 2 * s, std::min(hue.B() + 2 * s - kh, hy - kh / 2)), hue.w + 6 * s, kh };
        g.Fill({ knob.x, knob.y + 1 * s, knob.w, knob.h }, kh / 2, Argb(70, 0, 0, 0));
        g.Fill(knob, kh / 2, Argb(255, 255, 255, 255));
        g.Stroke(knob.Inset(0.5f), kh / 2 - 0.5f, Argb(60, 0, 0, 0), 1);
    }
    ring(L"pick:hue", hue, r10);
    add(L"pick:hue", hue, r10);
    v.pickHue = { hue.x, hue.y + oy, hue.w, hue.h };

    // the colour as it stands, and its #RRGGBB (a real text field sits in hexBox)
    ARGB now = HsvToRgb(m.pick.hue, m.pick.sat, m.pick.val);
    float ry = sv.B() + 16 * s, rh = 34 * s;
    RectF chip{ x, ry, 84 * s, rh };
    g.FillV(chip, r10, Mix(now, Argb(255, 255, 255, 255), 0.1f), now);
    g.Stroke(chip.Inset(0.5f), r10 - 0.5f, L.light ? Argb(40, 0, 0, 0) : Argb(40, 255, 255, 255), 1);
    RectF field{ chip.R() + 10 * s, ry, 130 * s, rh };
    g.Fill(field, 9 * s, L.field);
    g.Stroke(field.Inset(0.5f), 9 * s - 0.5f, v.focused == L"pick:hex" ? L.accent : L.border, v.focused == L"pick:hex" ? 1.5f * s : 1.f);
    g.Text(AccentHex(now), F(false, 13.5f * s), field.Inset(11 * s, 0), L.text);   // the text field covers this on Windows
    add(L"pick:hex", field, 9 * s, false);
    v.hexBox = { field.x, field.y + oy, field.w, field.h };

    // the presets, one tap each
    const auto& presets = AccentPresets();
    int n = (int)presets.size();
    float swY = ry + rh + 18 * s, sw = 26 * s;
    float sg = n > 1 ? std::min(12 * s, (w - 6 * s - n * sw) / (n - 1)) : 0;
    if (sg < 3 * s) {
        sw = (w - 6 * s - (n - 1) * 3 * s) / n;
        sg = 3 * s;
    }
    ARGB nowKey = now | 0xFF000000u;
    for (int i = 0; i < n; i++) {
        RectF e{ x + 3 * s + i * (sw + sg), swY, sw, sw };
        std::wstring tag = L"pick:sw:" + std::to_wstring(i);
        float grow = hover(tag) * 1.5f * s;
        RectF dd{ e.x - grow, e.y - grow, e.w + 2 * grow, e.h + 2 * grow };
        ARGB pc = presets[i].color;
        g.FillV(dd, dd.w / 2, Mix(pc, Argb(255, 255, 255, 255), 0.12f), Mix(pc, Partner(pc), 0.3f));
        g.StrokeEllipse(dd.Inset(0.5f), L.light ? Argb(40, 0, 0, 0) : Argb(40, 255, 255, 255), 1);
        if ((pc | 0xFF000000u) == nowKey) g.StrokeEllipse({ e.x - 3.5f * s, e.y - 3.5f * s, e.w + 7 * s, e.h + 7 * s }, L.text, 2 * s);
        ring(tag, e, sw / 2 + 2 * s);
        add(tag, { e.x - 3 * s, e.y - 3 * s, e.w + 6 * s, e.h + 6 * s }, sw / 2 + 3 * s);
    }

    // OK and Cancel at the bottom right
    float bh = 34 * s, bw = 96 * s, by = d.B() - pad - bh;
    RectF cancel{ d.R() - pad - bw, by, bw, bh }, ok{ cancel.x - 10 * s - bw, by, bw, bh };
    auto button = [&](const std::wstring& tag, const wchar_t* text, const RectF& r, bool accent) {
        float hv = hover(tag);
        bool down = v.pressed == tag;
        if (accent) {
            ARGB a = L.accent, b = Mix(L.accent, L.partner, 0.35f);
            if (hv > 0) a = Mix(a, Argb(255, 255, 255, 255), 0.12f * hv);
            g.FillH(r, r.h / 2, b, a);
        } else {
            g.Fill(r, r.h / 2, Mix(L.btn, L.btnHover, std::min(1.f, hv + (down ? 0.6f : 0))));
            g.Stroke(r.Inset(0.5f), r.h / 2 - 0.5f, L.hairline, 1);
        }
        TextOpts o;
        o.align = Align::Center;
        g.Text(text, F(false, 13 * s), r.Inset(6 * s, 0), accent ? L.ink : L.text, o);
        ring(tag, r, r.h / 2);
        add(tag, r, r.h / 2);
    };
    button(L"pick:ok", L"OK", ok, true);
    button(L"pick:cancel", L"Cancel", cancel, false);
}
}  // namespace

namespace {
// The page drawn once onto a see-through picture as tall as all of its content. Drawing over see-through
// and then laying the result over the background gives the same pixels as drawing straight onto the
// background (layering is associative), except the text, which is plain anti-aliased in the picture and
// ClearType when drawn straight. So the kept picture is only used while the page is moving; the frame it
// comes to rest on is drawn straight, as before.
struct PanelCache {
    std::unique_ptr<Image> layer;
    std::wstring key;
    float contentH = 0;
    std::vector<Hit> hits;
} g_panelCache;

const long long kPanelCacheMaxBytes = 96ll << 20;

std::wstring PanelKey(int w, const PanelModel& m, const Look& L, float s, const PanelVisual& v) {
    std::wstring k = std::to_wstring(w) + L"|" + std::to_wstring(std::lround(s * 1000)) + L"|" + std::to_wstring(v.modelGen) + L"|" +
                     std::to_wstring((int)L.mode) + L"|" + std::to_wstring(L.accent) + L"|" + std::to_wstring(L.card) + L"|" +
                     std::to_wstring(L.text) + L"|" + std::to_wstring(L.canvasTop) + L"|" + (v.keyboard ? L"k" : L"-") + L"|" +
                     v.pressed + L"|" + v.focused + L"|" + m.editing;
    for (auto& [t, a] : v.hover) k += L"|h" + t + L"=" + std::to_wstring(std::lround(a * 1000));
    for (auto& [t, a] : v.toggle) k += L"|t" + t + L"=" + std::to_wstring(std::lround(a * 1000));
    return k;
}

// Makes the kept picture match this state. False when it can't be kept (too big).
bool EnsurePanelCache(int w, const PanelModel& m, const Look& L, float s, PanelVisual& v) {
    PanelCache& c = g_panelCache;
    std::wstring key = PanelKey(w, m, L, s, v);
    if (c.layer && c.key == key) return true;
    c.layer.reset();
    c.key.clear();
    float contentH = PanelPage(m, L, (float)w, s, nullptr, nullptr, v);
    int h = std::max(1, (int)std::ceil(contentH));
    if ((long long)w * h * 4 > kPanelCacheMaxBytes) return false;
    std::unique_ptr<Image> layer(new Image(w, h));
    if (!layer->bmp) return false;
    std::vector<Hit> hits;
    {
        Paint g(*layer, false);
        PanelPage(m, L, (float)w, s, &g, &hits, v);
    }
    c.layer = std::move(layer);
    c.key = key;
    c.contentH = contentH;
    c.hits = std::move(hits);
    return true;
}

inline uint32_t Div255(uint32_t t) {
    t += 128;
    return (t + (t >> 8)) >> 8;
}

// dst = layer (premultiplied) over the opaque background, the layer shifted up by sy.
void ComposePanel(Image& dst, const Image& bg, const Image& layer, int sy) {
    int w = std::min(dst.w, std::min(bg.w, layer.w)), h = std::min(dst.h, bg.h);
    for (int y = 0; y < h; y++) {
        uint32_t* d = (uint32_t*)((uint8_t*)dst.px + (size_t)y * dst.stride);
        const uint32_t* b = (const uint32_t*)((const uint8_t*)bg.px + (size_t)y * bg.stride);
        int ly = y + sy;
        if (ly < 0 || ly >= layer.h) {
            memcpy(d, b, (size_t)w * 4);
            continue;
        }
        const uint32_t* l = (const uint32_t*)((const uint8_t*)layer.px + (size_t)ly * layer.stride);
        for (int x = 0; x < w; x++) {
            uint32_t sp = l[x], a = sp >> 24;
            if (a == 0) d[x] = b[x];
            else if (a == 255) d[x] = sp;
            else {
                uint32_t bp = b[x], inv = 255 - a;
                uint32_t r = ((sp >> 16) & 255) + Div255(((bp >> 16) & 255) * inv);
                uint32_t gg = ((sp >> 8) & 255) + Div255(((bp >> 8) & 255) * inv);
                uint32_t bb = (sp & 255) + Div255((bp & 255) * inv);
                d[x] = 0xFF000000u | (std::min(255u, r) << 16) | (std::min(255u, gg) << 8) | std::min(255u, bb);
            }
        }
    }
}

void PaintPanelChrome(Paint& g, Image& img, const Look& L, float s, PanelVisual& v, float contentH) {
    RectF th = ScrollThumb((float)img.w, (float)img.h, contentH, v.scrollY, s);
    if (th.h > 0) {
        float hv = 0;
        auto it = v.hover.find(L"scroll");
        if (it != v.hover.end()) hv = it->second;
        RectF r{ th.x + (1 - hv) * 2 * s, th.y, th.w - (1 - hv) * 2 * s, th.h };
        g.Fill(r, r.w / 2, L.light ? Argb(70 + (int)(50 * hv), 0, 0, 0) : Argb(70 + (int)(60 * hv), 255, 255, 255));
    }
    if (!v.stats.empty()) {
        RectF r{ 8 * s, img.h - 24 * s, img.w - 16 * s, 18 * s };
        g.Fill({ r.x - 4 * s, r.y - 2 * s, Measure(v.stats, F(false, 11 * s)).w + 8 * s, r.h + 4 * s }, 5 * s, L.light ? Argb(200, 255, 255, 255) : Argb(170, 0, 0, 0));
        TextOpts o;
        o.ellipsis = false;
        g.Text(v.stats, F(false, 11 * s), r, L.text, o);
    }
}
}  // namespace

void PaintPanel(Image& img, const PanelModel& m, const Look& L, float s, std::vector<Hit>& hits, PanelVisual& v, float& contentH) {
    v.usedCache = false;
    if (v.fast && !m.pick.open && m.editing.empty() && EnsurePanelCache(img.w, m, L, s, v)) {
        PanelCache& c = g_panelCache;
        contentH = c.contentH;
        hits = c.hits;
        float maxScroll = std::max(0.f, contentH - img.h);
        v.scrollY = std::round(std::max(0.f, std::min(v.scrollY, maxScroll)));
        ComposePanel(img, CachedCanvas(img.w, img.h, L), *c.layer, (int)v.scrollY);
        v.hexBox = v.pickSV = v.pickHue = {};
        v.usedCache = true;
        Paint g(img, true);
        PaintPanelChrome(g, img, L, s, v, contentH);
        return;
    }
    Paint g(img, true);
    g.Copy(CachedCanvas(img.w, img.h, L), 0, 0);
    // content is laid out in page coordinates and drawn shifted up by the (whole pixel) scroll position
    hits.clear();
    contentH = PanelPage(m, L, (float)img.w, s, nullptr, nullptr, v);
    float maxScroll = std::max(0.f, contentH - img.h);
    v.scrollY = std::round(std::max(0.f, std::min(v.scrollY, maxScroll)));
    g.Translate(0, -v.scrollY);
    PanelPage(m, L, (float)img.w, s, &g, m.pick.open ? nullptr : &hits, v);
    g.Translate(0, v.scrollY);
    if (m.pick.open) {
        PaintPicker(g, m, L, s, (float)img.w, (float)img.h, hits, v);
        return;
    }
    v.hexBox = v.pickSV = v.pickHue = {};
    PaintPanelChrome(g, img, L, s, v, contentH);
}

void WarmPanelCache(int w, int h, const PanelModel& m, const Look& L, float s, PanelVisual& v) {
    (void)h;
    if (m.pick.open || !m.editing.empty()) return;
    EnsurePanelCache(w, m, L, s, v);
}

void DropPanelCache() { g_panelCache = PanelCache(); }

// ================================================================== right-click menu

namespace {
// Logical sizes (times the scale). Rows are 32 tall like Windows 11's own menus; the shadow needs a margin
// of see-through picture around the card.
const float kMenuShadow = 12, kMenuPad = 4, kMenuRow = 32, kMenuSep = 9, kMenuRadius = 8, kMenuMinW = 184, kMenuMaxW = 340;
const float kMenuCheckX = 12, kMenuTextX = 36, kMenuSubW = 30, kMenuEndPad = 18;

Font& MenuFont(bool bold, float s) { return F(bold, 13 * s); }

bool AnySub(const std::vector<MenuItem>& items) {
    for (auto& it : items)
        if (!it.sub.empty()) return true;
    return false;
}

// The check mark and the submenu chevron are drawn from strokes, exactly centred on their row, at any scale.
void MenuCheck(Paint& g, float cx, float cy, ARGB c, float s) {
    float u = 4.6f * s;
    PointF p[3] = { { cx - u, cy + 0.1f * u }, { cx - 0.32f * u, cy + 0.78f * u }, { cx + u, cy - 0.78f * u } };
    Path path(false);
    path.Start();
    path.Line(p[0].x, p[0].y, p[1].x, p[1].y);
    path.Line(p[1].x, p[1].y, p[2].x, p[2].y);
    g.StrokePath(path, c, 1.8f * s, true);
}

void MenuChevron(Paint& g, float cx, float cy, ARGB c, float s) {
    float u = 3.4f * s;
    Path path(false);
    path.Start();
    path.Line(cx - u * 0.45f, cy - u, cx + u * 0.55f, cy);
    path.Line(cx + u * 0.55f, cy, cx - u * 0.45f, cy + u);
    g.StrokePath(path, c, 1.5f * s, true);
}
}  // namespace

MenuLayout LayoutMenu(const std::vector<MenuItem>& items, float s) {
    MenuLayout l;
    float textW = 0;
    for (auto& it : items)
        if (!it.separator) textW = std::max(textW, Measure(it.text, MenuFont(it.bold, s)).w);
    float right = (AnySub(items) ? kMenuSubW : kMenuEndPad) * s;
    float cw = std::ceil(std::min(kMenuMaxW * s, std::max(kMenuMinW * s, kMenuPad * s + kMenuTextX * s + textW + right + kMenuPad * s)));
    float m = std::ceil(kMenuShadow * s);
    float y = m + kMenuPad * s;
    for (auto& it : items) {
        float h = (it.separator ? kMenuSep : kMenuRow) * s;
        l.rows.push_back({ m + kMenuPad * s, std::round(y), cw - 2 * kMenuPad * s, std::round(y + h) - std::round(y) });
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
    g.Clear(0);
    const RectF& c = l.card;
    float rad = kMenuRadius * s;
    // A soft shadow under the card, a little lower than it, so the menu lifts off whatever is behind.
    {
        int steps = 6;
        float spread = (kMenuShadow - 2) * s;
        int strength = L.light ? 26 : 70;
        for (int i = steps; i >= 1; i--) {
            float d = spread * i / steps;
            int a = strength * (steps - i + 1) / (steps * (steps + 1) / 2);
            g.Fill({ c.x - d, c.y - d + 2 * s, c.w + 2 * d, c.h + 2 * d }, rad + d, Argb(a, 0, 0, 0));
        }
    }
    g.Fill(c, rad, L.menuBack);
    // The lit edge of the family's glass cards: brighter along the top, the theme's menu edge further down.
    g.StrokeV(c.Inset(0.5f), rad - 0.5f, L.light ? L.menuEdge : Mix(L.menuEdge, L.edgeTop, 0.55f), L.menuEdge, 1);
    Font& normal = MenuFont(false, s);
    Font& bold = MenuFont(true, s);
    bool subs = AnySub(items);
    for (size_t i = 0; i < items.size() && i < l.rows.size(); i++) {
        const MenuItem& it = items[i];
        RectF r = l.rows[i];
        if (it.separator) {
            float inset = 10 * s;
            g.FillRect({ r.x + inset, std::round(r.CY()), r.w - 2 * inset, std::max(1.f, std::round(s)) }, L.menuSep);
            continue;
        }
        bool lit = (int)i == hot || (int)i == open;
        if (lit && it.enabled) {
            g.Fill(r, 6 * s, L.menuHi);
            // a short accent stroke at the row's left edge: the same marker as the Settings page's choices
            float bh = std::round(14 * s), bw = std::max(2.f, std::round(3 * s));
            g.Fill({ r.x + 1 * s, std::round(r.CY() - bh / 2), bw, bh }, bw / 2, L.light ? L.accentText : L.accent);
        }
        ARGB tc = !it.enabled ? L.dim : L.text;
        if (it.checked) MenuCheck(g, r.x + (kMenuCheckX + 6) * s, r.CY(), it.enabled ? (L.light ? L.accentText : L.accent) : L.dim, s);
        float tx = r.x + kMenuTextX * s;
        float right = (subs ? kMenuSubW : kMenuEndPad) * s;
        TextOpts o;
        g.Text(it.text, it.bold ? bold : normal, { tx, r.y, r.R() - right - tx + 4 * s, r.h }, tc, o);
        if (!it.sub.empty()) MenuChevron(g, r.R() - 14 * s, r.CY(), it.enabled ? L.sub : L.dim, s);
    }
}
