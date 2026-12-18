// The Settings window's layout: a side list (small grey group headings, a Dark | OLED pill at the bottom) and one
// content card per section with a bold title; each row has a bold title, a muted line, its control on the right and
// a thin divider. Every number here is DrinkUIKit's (Pages.cs / Controls.cs), in kit pixels times st.s.
#include "panelcore.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <memory>

namespace panel {

using namespace gfx;
using ui::Fx;
using ui::Ui;

namespace {

uint64_t Mixh(uint64_t h, uint64_t v) { return (h ^ (v + 0x9E3779B97F4A7C15ull + (h << 6) + (h >> 2))) * 1099511628211ull; }
uint64_t HashS(uint64_t h, const std::wstring& s) {
    for (wchar_t c : s) h = Mixh(h, c);
    return h;
}
uint64_t HashF(uint64_t h, float f) { return Mixh(h, (uint64_t)(int64_t)std::lround(f * 4)); }
uint64_t HashR(uint64_t h, const RectF& r) { return HashF(HashF(HashF(HashF(h, r.x), r.y), r.w), r.h); }

const wchar_t* kNames[kSections] = { L"General", L"Widget", L"Devices", L"Alerts", L"Startup & tray", L"Diagnostics" };

// ---- the pieces every page is made of ----
struct B {
    Ui m;                // for measuring text only
    float s;
    bool body = false;   // adding to the scrolling list
    int layer = 0;
    B(Paint& p, const Look& L, float scale) : m{ p, L, scale }, s(scale) {}
    float S(float v) const { return v * s; }

    Cmd& Add(RectF bounds, uint64_t sig, std::function<void(const Ui&)> fn) {
        st.cmds.push_back({ bounds, sig, body, std::move(fn) });
        return st.cmds.back();
    }
    void Hit(const std::wstring& id, const RectF& r, float rad, bool focusable = true, bool drag = false, const std::wstring& tip = L"") {
        st.hits.push_back({ id, r, rad, focusable, body, drag, layer, tip });
    }

    void Text(const RectF& r, const std::wstring& t, ARGB c, float px = 13, bool bold = false, Align a = Align::Left, const std::wstring& tipId = L"") {
        if (t.empty() || r.w <= 0) return;
        RectF bounds = r;
        bounds.x -= 2;
        bounds.w += 4;
        Add(bounds, HashS(HashR(Mixh(c, (uint64_t)(px * 10) + bold), r), t), [=](const Ui& u) { u.Text(t, r, c, px, bold, a); });
        if (!tipId.empty() && m.Width(t, px, bold) > r.w + 1) Hit(tipId, r, 4, false, false, t);
    }

    // a thin line between rows
    void Line(float x0, float x1, float y, ARGB c) {
        RectF r{ x0, std::floor(y), x1 - x0, std::max(1.f, std::round(s * .75f)) };
        Add(r, Mixh(HashR(7, r), c), [=](const Ui& u) { u.g.FillRect(r, c); });
    }

    // ---- controls ----
    void Toggle(const std::wstring& tag, float x, float y, bool value) {
        std::wstring id = L"act:" + tag;
        RectF r{ x, y, S(44), S(24) };
        Add(r.Inset(-S(14)), Mixh(HashR(11, r), value), [=](const Ui& u) {
            Fx f = FxOf(id);
            float on = st.anim.To(Key(id) + ".c", value ? 1.f : 0.f, 200, st.now);
            float knob = st.anim.Spring(Key(id) + ".k", value ? 1.f : 0.f, 520, 30, st.now);
            u.Toggle(x, y, on, knob, f);
        });
        Hit(id, r, S(12));
    }

    // kind: 0 normal, 1 accent, 2 ghost, 3 danger
    void Button(const std::wstring& id, const RectF& r, const std::wstring& label, int kind) {
        Add(r.Inset(-S(14)), Mixh(HashS(HashR(13, r), label), kind), [=](const Ui& u) { u.Button(r, label, kind, FxOf(id)); });
        Hit(id, r, r.h / 2);
    }

    // Segmented pills: item ids are "act:<base><n>" (run through PanelAction); the highlight glides to the pick.
    float Segs(const std::wstring& base, float x, float y, const std::vector<std::wstring>& items, int sel, float maxW, float pad = 26) {
        std::vector<float> w = m.SegWidths(items, maxW, pad);
        float total = m.SegmentsTotal(w);
        RectF all{ x, y, total, S(34) };
        std::wstring key = L"seg:" + base + std::to_wstring((int)x);
        uint64_t sig = Mixh(HashR(19, all), (uint64_t)sel);
        for (auto& it : items) sig = HashS(sig, it);
        float four = S(4);
        Add(all.Inset(-S(6)), sig, [=](const Ui& u) {
            float at = four;
            for (int i = 0; i < sel; i++) at += w[i];
            float px = st.anim.To(Key(key) + ".x", x + at, 260, st.now);
            float pw = st.anim.To(Key(key) + ".w", w[sel], 260, st.now);
            std::vector<Fx> fx;
            for (size_t i = 0; i < items.size(); i++) fx.push_back(FxOf(L"act:" + base + std::to_wstring(i)));
            u.Segments(x, y, items, w, sel, px, pw, fx);
        });
        float cx = x + four;
        for (size_t i = 0; i < items.size(); i++) {
            Hit(L"act:" + base + std::to_wstring(i), { cx, y + S(4), w[i], S(26) }, S(13));
            cx += w[i];
        }
        return total;
    }
};

// ---- rows ----
struct Page {
    B& b;
    float x0, x1;        // inner left and right (window pixels)
    float y = 0;         // next row, from the top of the list
    bool first = true;
    float s;
    Page(B& bb, float l, float r) : b(bb), x0(l), x1(r), s(bb.s) {}
    float S(float v) const { return v * s; }

    // A row: bold title and a muted line on the left, the control (ctlW x ctlH) on the right centred on the row, or
    // under the words (stacked). The row's divider sits on its top edge.
    RectF Row(const std::wstring& title, const std::wstring& sub, float ctlW, float ctlH, bool stacked, RectF* ctl, bool divider = true) {
        float textRight = x1 - (stacked || ctlW <= 0 ? 0 : ctlW + S(24));
        float h = stacked ? S(62) + ctlH + S(14) : std::max(S(64), ctlH + S(28));
        if (!first && divider) b.Line(x0, x1, y, AppLook().border);
        first = false;
        bool hasSub = !sub.empty();
        float ty = y + (hasSub || stacked ? S(14) : (h - S(22)) / 2);
        b.Text({ x0, ty, textRight - x0, S(22) }, title, AppLook().text, 14, true, Align::Left, L"tip:" + title);
        if (hasSub) b.Text({ x0, y + S(37), textRight - x0, S(20) }, sub, AppLook().sub, 12, false, Align::Left, L"tip:" + title + L".sub");
        if (ctl) {
            if (stacked) *ctl = { x0, y + S(62), std::min(ctlW > 0 ? ctlW : x1 - x0, x1 - x0), ctlH };
            else *ctl = { x1 - ctlW, y + (h - ctlH) / 2, ctlW, ctlH };
        }
        RectF row{ x0, y, x1 - x0, h };
        y += h;
        return row;
    }
};

// ================================================================== sidebar

void NavIcon(const Ui& u, int i, const RectF& r, ARGB c) {
    Paint& g = u.g;
    float k = u.s, w = 1.6f * k, x = r.x, y = r.y;
    switch (i) {
        case kGeneral:   // two sliders (the kit's own icon)
            g.Line(x, y + 4 * k, x + 16 * k, y + 4 * k, c, w);
            g.StrokeEllipse({ x + 9 * k, y + 1.5f * k, 5 * k, 5 * k }, c, w);
            g.Line(x, y + 12 * k, x + 16 * k, y + 12 * k, c, w);
            g.StrokeEllipse({ x + 2 * k, y + 9.5f * k, 5 * k, 5 * k }, c, w);
            break;
        case kWidget:   // a pill with a dot and a dash
            g.Stroke({ x, y + 3 * k, 16 * k, 10 * k }, 5 * k, c, w);
            g.FillEllipse({ x + 3.5f * k, y + 6.5f * k, 3 * k, 3 * k }, c);
            g.Line(x + 9 * k, y + 8 * k, x + 12.5f * k, y + 8 * k, c, w);
            break;
        case kDevices:   // a mouse
            g.Stroke({ x + 3.5f * k, y, 9 * k, 16 * k }, 4.5f * k, c, w);
            g.Line(x + 8 * k, y + .5f * k, x + 8 * k, y + 6 * k, c, w);
            break;
        case kAlerts: {   // a bell
            Path p(false);
            p.Start();
            p.Line(x + 3 * k, y + 12 * k, x + 3.5f * k, y + 6.5f * k);
            p.Bezier(x + 3.5f * k, y + 6.5f * k, x + 3.5f * k, y + 3 * k, x + 12.5f * k, y + 3 * k, x + 12.5f * k, y + 6.5f * k);
            p.Line(x + 12.5f * k, y + 6.5f * k, x + 13 * k, y + 12 * k);
            p.Line(x + 13 * k, y + 12 * k, x + 3 * k, y + 12 * k);
            g.StrokePath(p, c, w, true);
            g.Line(x + 6.3f * k, y + 14.6f * k, x + 9.7f * k, y + 14.6f * k, c, w);
            break;
        }
        case kStartup:   // power
            g.Arc({ x + 2 * k, y + 2.5f * k, 12 * k, 12 * k }, -55, 290, c, w, true);
            g.Line(x + 8 * k, y, x + 8 * k, y + 7 * k, c, w);
            break;
        default: {   // diagnostics: a pulse line
            Path p(false);
            p.Start();
            p.Line(x, y + 8 * k, x + 4 * k, y + 8 * k);
            p.Line(x + 4 * k, y + 8 * k, x + 6.5f * k, y + 2 * k);
            p.Line(x + 6.5f * k, y + 2 * k, x + 9.5f * k, y + 14 * k);
            p.Line(x + 9.5f * k, y + 14 * k, x + 11.5f * k, y + 8 * k);
            p.Line(x + 11.5f * k, y + 8 * k, x + 16 * k, y + 8 * k);
            g.StrokePath(p, c, w, true);
            break;
        }
    }
}

void BuildNav(B& b) {
    float s = st.s, navW = st.navR.w;
    float H = (float)st.H;
    b.body = false;
    float open = std::max(0.f, std::min(1.f, (navW - 56 * s) / (132 * s)));   // 0 folded .. 1 open
    float pad = (8 + 4 * open) * s;
    bool showText = open > .08f;

    // the logo: the colourless mark; clicking it folds and opens the list
    RectF logo{ pad, 14 * s, navW - 2 * pad, 36 * s };
    b.Add(logo.Inset(-2 * s), HashR(31, logo) + showText, [=](const Ui& u) {
        Fx f = FxOf(L"ui:fold");
        u.g.Fill(logo, 10 * u.s, ui::AlphaMul(u.L.accent, .14f * f.hover));
        float mk = 28 * u.s;
        u.Mark({ logo.x + (showText ? 6 * u.s : (logo.w - mk) / 2), logo.CY() - mk / 2, mk, mk }, Argb(255, 255, 255, 255));
        if (showText) u.Text(L"Juice", { logo.x + 40 * u.s, logo.y, std::max(0.f, logo.w - 44 * u.s), logo.h }, u.L.text, 16, true);
    });
    b.Hit(L"ui:fold", logo, 10 * s);

    // group headings and the six items
    const wchar_t* groups[2] = { L"App", L"System" };
    float itemY[kSections], headY[2], y = 64 * s;
    for (int gi = 0; gi < 2; gi++) {
        headY[gi] = y;
        if (showText) {
            float hy = y;
            const wchar_t* gname = groups[gi];
            b.Add({ pad, y, navW - 2 * pad, 22 * s }, HashS(41 + gi, gname) + (uint64_t)(open * 20), [=](const Ui& u) {
                u.Text(gname, { pad + 10 * u.s, hy, navW - 2 * pad, 22 * u.s }, ui::AlphaMul(u.L.dim, open), 11);
            });
        }
        y += (showText ? 24 : 6) * s;
        for (int k = 0; k < 3; k++) {
            itemY[gi * 3 + k] = y;
            y += 40 * s;
        }
        y += 8 * s;
    }

    // the lifted pane under the chosen item glides between them (the kit's "Card" side list)
    int cur = st.section;
    float lo = itemY[0], hi = itemY[kSections - 1] + 36 * s;
    float itemYs[kSections];
    std::copy(itemY, itemY + kSections, itemYs);
    b.Add({ pad - 4 * s, lo - 4 * s, navW - 2 * pad + 8 * s, hi - lo + 8 * s }, Mixh(51, cur) + (uint64_t)navW, [=](const Ui& u) {
        float yy = st.anim.To("navsel", itemYs[cur], 260, st.now);
        RectF sel{ pad, yy, navW - 2 * pad, 36 * u.s };
        u.g.Fill(sel, 10 * u.s, u.L.inner);
        u.g.Stroke(sel, 10 * u.s, u.L.edge, u.s);
    });
    for (int i = 0; i < kSections; i++) {
        RectF r{ pad, itemY[i], navW - 2 * pad, 36 * s };
        std::wstring id = L"ui:section:" + std::to_wstring(i);
        bool sel = i == cur;
        b.Add(r.Inset(-6 * s), Mixh(61 + i, sel) + (uint64_t)(open * 20), [=](const Ui& u) {
            Fx f = FxOf(id);
            u.g.ScaleAbout(r.CX(), r.CY(), 1 - .045f * f.press + .02f * ui::Bump(f.pulse));
            if (!sel) u.g.Fill(r, 10 * u.s, ui::AlphaMul(u.L.accent, .12f * f.hover));
            ARGB c = sel ? u.L.accentText : Mix(u.L.sub, u.L.text, f.hover);
            float ix = r.x + (r.w - 16 * u.s) / 2 * (1 - open) + 10 * u.s * open;
            NavIcon(u, i, { ix, r.y + 10 * u.s, 16 * u.s, 16 * u.s }, c);
            if (open > .08f)
                u.Text(kNames[i], { r.x + 36 * u.s, r.y, std::max(0.f, r.w - 38 * u.s), r.h }, ui::AlphaMul(sel ? u.L.text : Mix(u.L.sub, u.L.text, f.hover), open), 13);
            u.g.Restore();
        });
        b.Hit(id, r, 10 * s);
    }

    // the theme pill at the bottom: Dark | OLED
    if (open > .9f) {
        b.Add({ 12 * s, H - 96 * s, navW - 24 * s, 24 * s }, 71, [=](const Ui& u) { u.Text(L"Theme", { 16 * u.s, H - 92 * u.s, 100 * u.s, 18 * u.s }, u.L.dim, 11); });
        b.Segs(L"theme:", 12 * s, H - 70 * s, { L"Dark", L"OLED" }, st.model.theme == ThemeMode::Dark ? 0 : 1, navW - 24 * s, 14);
    } else if (open < .1f) {
        RectF r{ 9 * s, H - 70 * s, 34 * s, 34 * s };
        bool oled = st.model.theme == ThemeMode::Oled;
        std::wstring id = oled ? L"act:theme:0" : L"act:theme:1";
        b.Add(r.Inset(-14 * s), 73 + oled, [=](const Ui& u) {
            u.Button(r, L"", 0, FxOf(id));
            RectF d{ r.x + 10 * u.s, r.y + 10 * u.s, 14 * u.s, 14 * u.s };
            u.g.StrokeEllipse(d, u.L.text, 1.4f * u.s);
            u.g.Arc(d.Inset(-3 * u.s), 90, 180, u.L.text, 7 * u.s, false);
        });
        b.Hit(id, r, r.h / 2);
    }
    std::wstring version = st.model.version;
    b.Add({ 0, H - 28 * s, navW, 18 * s }, HashS(81, version) + (open > .5f), [=](const Ui& u) {
        if (open > .5f) u.Text(L"v" + version, { 0, H - 28 * u.s, navW, 18 * u.s }, u.L.dim, 10.5f, false, Align::Center);
    });
}

// ================================================================== pages

void PageGeneral(Page& p) {
    B& b = p.b;
    const PanelModel& m = st.model;
    bool wide = p.x1 - p.x0 > 560 * st.s;
    RectF c;
    {   // theme
        std::vector<std::wstring> items = { L"Dark", L"OLED" };
        float w = b.m.SegmentsTotal(b.m.SegWidths(items, 0));
        p.Row(L"Theme", L"Dark or OLED black. Minibar's Apply to all apps sets it too.", w, b.S(34), false, &c, false);
        b.Segs(L"theme:", c.x, c.y, items, m.theme == ThemeMode::Dark ? 0 : 1, 0);
    }
    {   // accent: the colours sit under the words, with the hex and Reset on the title line
        const auto& sw = AccentSwatches();
        int count = (int)sw.size() + 1;
        float cell = b.S(36), width = p.x1 - p.x0;
        int cols = std::max(1, (int)std::floor(width / cell));
        int rows = (count + cols - 1) / cols;
        float rowTop = p.y;
        p.Row(L"Accent colour", L"Used for the glow, switches and level bars.", 0, rows * cell, true, &c);
        float rw = b.m.Width(L"Reset", 12) + b.S(34);
        RectF reset{ p.x1 - rw, rowTop + b.S(12), rw, b.S(30) };
        std::wstring hex = AccentHex(m.accent);
        float hw = b.m.Width(hex, 12.5f, true);
        b.Text({ reset.x - hw - b.S(12), reset.y, hw + b.S(4), reset.h }, hex, AppLook().sub, 12.5f, true, Align::Right);
        b.Button(L"act:accentreset", reset, L"Reset", 2);
        int sel = SwatchIndex(m.accent);
        bool custom = sel < 0;
        for (int i = 0; i < count; i++) {
            bool plus = i == (int)sw.size();
            RectF cellR{ c.x + (i % cols) * cell, c.y + (i / cols) * cell, cell, cell };
            std::wstring id = plus ? L"ui:picker" : L"act:accent:" + std::to_wstring(i);
            ARGB colour = plus ? m.accent : sw[i];
            bool picked = plus ? custom : i == sel;
            b.Add(cellR.Inset(-b.S(8)), Mixh(HashR(91 + i, cellR), picked) + colour, [=](const Ui& u) {
                float ring = st.anim.To(Key(id) + ".r", picked ? 1.f : 0.f, 200, st.now);
                u.Swatch(cellR.CX(), cellR.CY(), 11 * u.s, colour, FxOf(id), ring, plus && !custom);
            });
            b.Hit(id, cellR, cell / 2);
        }
    }
    {   // zoom
        float w = b.S(36 + 8 + 60 + 8 + 36 + 12 + 76);
        p.Row(L"Zoom", L"Size of this window and the widget. Ctrl + wheel works, Ctrl+0 resets.", w, b.S(36), !wide, &c);
        float x = c.x;
        b.Button(L"act:zoomstep:0", { x, c.y, b.S(36), b.S(36) }, L"-", 0);
        x += b.S(44);
        b.Text({ x, c.y, b.S(60), b.S(36) }, std::to_wstring(m.zoom) + L"%", AppLook().text, 13, true, Align::Center);
        x += b.S(68);
        b.Button(L"act:zoomstep:2", { x, c.y, b.S(36), b.S(36) }, L"+", 0);
        x += b.S(48);
        b.Button(L"act:zoomreset", { x, c.y, b.S(76), b.S(36) }, L"Reset", 0);
    }
    p.Row(L"Smooth animations", L"Hover fades, switches and scrolling glide. Off makes every change instant.", b.S(44), b.S(24), false, &c);
    b.Toggle(L"smooth", c.x, c.y, m.smooth);
    p.Row(L"Reduced effects", L"Turns off the corner glow and the halos. Lighter on the screen and the battery.", b.S(44), b.S(24), false, &c);
    b.Toggle(L"reduced", c.x, c.y, m.reduced);
}

void PageWidget(Page& p) {
    B& b = p.b;
    const PanelModel& m = st.model;
    RectF c;
    p.Row(L"Show the widget", L"A small floating pill with your batteries. Click it to open Juice.", b.S(44), b.S(24), false, &c, false);
    b.Toggle(L"widget", c.x, c.y, m.widget);
    p.Row(L"Keep it on top", L"Stays above other windows.", b.S(44), b.S(24), false, &c);
    b.Toggle(L"ontop", c.x, c.y, m.onTop);
    p.Row(L"Show device names", L"Names beside each level in the compact and full styles.", b.S(44), b.S(24), false, &c);
    b.Toggle(L"names", c.x, c.y, m.names);
    {   // the three styles, with a small picture each
        float gap = b.S(12), width = p.x1 - p.x0;
        float cw = std::min(b.S(190), (width - 2 * gap) / 3), ch = b.S(118);
        p.Row(L"Style", L"Pill is the smallest. Drag it to move it, right-click for a menu.", 0, ch + b.S(4), true, &c);
        const wchar_t* names[3] = { L"Pill", L"Compact", L"Full" };
        for (int i = 0; i < 3; i++) {
            RectF r{ c.x + i * (cw + gap), c.y, cw, ch };
            std::wstring id = L"act:wstyle:" + std::to_wstring(i);
            bool sel = (int)m.widgetStyle == i;
            std::wstring name = names[i];
            b.Add(r.Inset(-b.S(14)), Mixh(HashR(101 + i, r), sel), [=](const Ui& u) {
                Fx f = FxOf(id);
                float on = st.anim.To(Key(id) + ".s", sel ? 1.f : 0.f, 220, st.now);
                u.g.ScaleAbout(r.CX(), r.CY(), 1 - .04f * f.press + .016f * ui::Bump(f.pulse));
                u.Halo(r, 12 * u.s, u.L.accent, f.hover * .25f);
                u.g.Fill(r, 12 * u.s, Mix(u.L.inner, u.L.accent, std::max(.24f * on, .1f * f.hover)));
                u.g.Stroke(r, 12 * u.s, Mix(Mix(u.L.border, u.L.accent, .6f * f.hover), u.L.accent, on), u.s * (1 + on));
                RectF pv{ r.x + 8 * u.s, r.y + 8 * u.s, r.w - 16 * u.s, 70 * u.s };
                u.g.Fill(pv, 8 * u.s, u.L.bg);
                u.g.Stroke(pv, 8 * u.s, u.L.edge, u.s);
                PaintWidgetPreview(u, pv, (WidgetStyle)i, sel);
                u.Text(name, { r.x + 14 * u.s, r.y + 86 * u.s, r.w - 34 * u.s, 24 * u.s }, sel ? u.L.text : u.L.sub, 13, true);
                if (sel) u.g.Fill({ r.R() - 22 * u.s, r.y + 94 * u.s, 9 * u.s, 9 * u.s }, 4.5f * u.s, u.L.accent);
                u.g.Restore();
            });
            b.Hit(id, r, 12 * st.s);
        }
    }
    p.Row(L"Position", L"Juice remembers where you put it on each monitor.", b.S(150), b.S(36), false, &c);
    b.Button(L"act:resetpos", c, L"Reset position", 0);
}

const float kDevRow = 68;   // kit px

void PageDevices(Page& p) {
    B& b = p.b;
    const PanelModel& m = st.model;
    RectF c;
    float rw = b.m.Width(L"Reset order", 13) + b.S(34);
    p.Row(L"Order", L"The order in the widget and the tray. Drag the dots or use the arrows.", rw, b.S(34), false, &c, false);
    b.Button(L"act:resetorder", { c.x, c.y, rw, b.S(34) }, L"Reset order", 0);
    float listTop = p.y;
    int n = (int)m.devices.size();
    if (!n) {
        b.Text({ p.x0, listTop + b.S(14), p.x1 - p.x0, b.S(60) }, L"Looking for your devices... They show up here within a minute.", AppLook().sub, 13);
        p.y += b.S(80);
        return;
    }
    float rowH = b.S(kDevRow);
    p.y += rowH * n;
    st.devListTop = listTop;
    st.devRowH = rowH;
    RectF listR{ p.x0 - b.S(14), listTop, p.x1 - p.x0 + b.S(28), rowH * n };
    // the order shown while one row is being dragged: the dragged one moves to where it would land
    std::vector<int> slot(n);
    for (int i = 0; i < n; i++) slot[i] = i;
    int dragged = -1;
    for (int i = 0; i < n; i++)
        if (!st.dragDev.empty() && m.devices[i].key == st.dragDev) dragged = i;
    if (dragged >= 0) {
        int to = std::max(0, std::min(n - 1, st.dragDevTo));
        for (int i = 0; i < n; i++) {
            if (i == dragged) slot[i] = to;
            else if (dragged < to && i > dragged && i <= to) slot[i] = i - 1;
            else if (dragged > to && i >= to && i < dragged) slot[i] = i + 1;
        }
    }
    for (int i = 0; i < n; i++) {
        const DevRow d = m.devices[i];
        std::wstring key = d.key;
        bool editing = st.editing == key;
        bool isDrag = i == dragged;
        float x0 = p.x0, x1 = p.x1;
        // right to left: rename, down, up, shown, percent
        float pencil = x1 - b.S(32), down = pencil - b.S(38), up = down - b.S(38), tog = up - b.S(14) - b.S(44);
        float pctW = b.m.Width(L"100%", 15, true), pct = tog - b.S(14) - pctW;
        float chipX = x0 + b.S(30), textX = chipX + b.S(48), textR = pct - b.S(12);
        std::wstring line = d.via;
        if (!d.present) line = L"Off right now";
        else if (d.hidden) line = d.via.empty() ? L"Hidden" : d.via + L" - hidden";
        else if (d.stale) line = d.seen.empty() ? L"Asleep" : d.seen;
        else if (d.charging) line = d.via.empty() ? L"Charging" : d.via + L" - charging";
        std::wstring name = d.name.empty() ? L"(no name)" : d.name;
        std::wstring pcts = d.present && d.percent >= 0 ? std::to_wstring(d.percent) + L"%" : L"";
        bool quiet = d.hidden || !d.present || d.stale;
        uint64_t sig = HashS(HashS(HashR(111, listR), name), line);
        sig = Mixh(Mixh(sig, (uint64_t)(d.percent + 2) * 7 + d.hidden * 3 + (uint64_t)d.kind * 131 + editing), (uint64_t)d.tone * 5 + slot[i] * 977 + n * 13 + (i == 0) * 3 + (i == n - 1) * 7);
        if (editing) st.editBox = { textX, listTop + slot[i] * rowH + (rowH - b.S(38)) / 2, std::max(b.S(60), pct - b.S(8) - textX), b.S(38) };
        b.Add(listR.Inset(-b.S(12)), sig, [=](const Ui& u) {
            const Look& L = u.L;
            float target = listTop + slot[i] * rowH;
            float y = isDrag ? st.dragDevY : st.anim.To(Key(L"devrow:" + key), target, 220, st.now);
            if (isDrag) st.anim.Set(Key(L"devrow:" + key), st.dragDevY, st.now);
            float lift = st.anim.To(Key(L"lift:" + key), isDrag ? 1.f : 0.f, 160, st.now);
            RectF row{ x0 - 10 * u.s, y + 3 * u.s - 2 * lift * u.s, x1 - x0 + 20 * u.s, rowH - 6 * u.s };
            if (lift > .01f) {
                u.Halo(row, 12 * u.s, Argb(255, 0, 0, 0), .5f * lift);
                u.g.Fill(row, 12 * u.s, Mix(L.card, L.raised, lift));
                u.g.Stroke(row, 12 * u.s, ui::AlphaMul(L.edge, lift), u.s);
            }
            if (slot[i] > 0 && lift < .5f) u.g.FillRect({ x0, std::floor(y), x1 - x0, std::max(1.f, std::round(u.s * .75f)) }, ui::AlphaMul(L.border, 1 - 2 * lift));
            float cy = y + rowH / 2;
            Fx hf = FxOf(L"dev:" + key);
            u.Handle({ x0 + 2 * u.s, cy - 12 * u.s, 20 * u.s, 24 * u.s }, Mix(L.dim, L.text, std::max(hf.hover, lift)));
            RectF chip{ chipX, cy - 18 * u.s, 36 * u.s, 36 * u.s };
            ARGB tint = quiet ? L.stale : d.tone == Tone::Low ? L.low : d.tone == Tone::Warn ? L.warn : L.accent;
            u.g.Fill(chip, 11 * u.s, ui::AlphaMul(tint, quiet ? .12f : .16f));
            float gs = 22 * u.s;
            DrawKeptGlyph(u.g, d.kind, quiet ? L.dim : L.text, chip.CX() - gs / 2, chip.CY() - gs / 2, gs);
            if (editing) {
                float f = st.anim.To("field.edit", 1.f, 220, st.now);
                u.Field({ textX, cy - 19 * u.s, std::max(60 * u.s, pct - 8 * u.s - textX), 38 * u.s }, f, 0);
            } else {
                u.Text(name, { textX, cy - 22 * u.s, std::max(10.f, textR - textX), 22 * u.s }, quiet ? L.dim : L.text, 14, true);
                u.Text(line, { textX, cy + 1 * u.s, std::max(10.f, textR - textX), 20 * u.s }, L.sub, 12);
                if (!pcts.empty())
                    u.Text(pcts, { pct, cy - 14 * u.s, pctW + 4 * u.s, 28 * u.s }, quiet ? L.dim : (d.tone == Tone::Low || d.tone == Tone::Warn) ? ToneColor(L, d.tone) : L.text, 15, true, Align::Right);
            }
            std::wstring tid = L"act:vis:" + key;
            float on = st.anim.To(Key(tid) + ".c", d.hidden ? 0.f : 1.f, 200, st.now);
            float knob = st.anim.Spring(Key(tid) + ".k", d.hidden ? 0.f : 1.f, 520, 30, st.now);
            u.Toggle(tog, cy - 12 * u.s, on, knob, FxOf(tid));
            u.IconButton({ up, cy - 16 * u.s, 32 * u.s, 32 * u.s }, Ui::Icon::Up, FxOf(L"act:moveup:" + key), i > 0);
            u.IconButton({ down, cy - 16 * u.s, 32 * u.s, 32 * u.s }, Ui::Icon::Down, FxOf(L"act:movedown:" + key), i < n - 1);
            u.IconButton({ pencil, cy - 16 * u.s, 32 * u.s, 32 * u.s }, Ui::Icon::Pencil, FxOf(L"ui:rename:" + key));
        });
        // hits sit on the slots (the rows glide into them)
        float top = listTop + slot[i] * rowH, cy = top + rowH / 2;
        b.Hit(L"dev:" + key, { x0, top + b.S(6), b.S(26), rowH - b.S(12) }, b.S(8), false, true);
        b.Hit(L"act:vis:" + key, { tog, cy - b.S(12), b.S(44), b.S(24) }, b.S(12));
        if (i > 0) b.Hit(L"act:moveup:" + key, { up, cy - b.S(16), b.S(32), b.S(32) }, b.S(16));
        if (i < n - 1) b.Hit(L"act:movedown:" + key, { down, cy - b.S(16), b.S(32), b.S(32) }, b.S(16));
        b.Hit(L"ui:rename:" + key, { pencil, cy - b.S(16), b.S(32), b.S(32) }, b.S(16));
        if (!editing) b.Hit(L"tip:dev:" + key, { textX, top + b.S(8), std::max(10.f, textR - textX), rowH - b.S(16) }, 4, false, false, name + (line.empty() ? L"" : L" - " + line));
    }
}

void PageAlerts(Page& p) {
    B& b = p.b;
    const PanelModel& m = st.model;
    const int steps[] = { 0, 10, 15, 20, 25, 30 };
    std::vector<std::wstring> items;
    int sel = 3;
    for (int i = 0; i < 6; i++) {
        items.push_back(AlertLabel(steps[i]));
        if (steps[i] == m.alertAt) sel = i;
    }
    float w = b.m.SegmentsTotal(b.m.SegWidths(items, 0, 22));
    bool stacked = p.x1 - p.x0 < w + b.S(300);
    RectF c;
    p.Row(L"Low-battery alert", L"Juice shows a notification when a device drops to this level.", w, b.S(34), stacked, &c, false);
    b.Segs(L"alert:", c.x, c.y, items, sel, 0, 22);
    p.Row(L"While you play", L"Alerts are held back during games and full-screen apps, and shown when you are done.", 0, 0, false, nullptr);
}

void PageStartup(Page& p) {
    B& b = p.b;
    const PanelModel& m = st.model;
    RectF c;
    p.Row(L"Start with Windows", L"Juice opens quietly in the tray when you sign in.", b.S(44), b.S(24), false, &c, false);
    b.Toggle(L"autostart", c.x, c.y, m.autostart);
    std::vector<std::wstring> items = { L"Symbol and ring", L"Number" };
    float w = b.m.SegmentsTotal(b.m.SegWidths(items, 0));
    bool stacked = p.x1 - p.x0 < w + b.S(300);
    p.Row(L"Taskbar icons", L"How each device shows in the taskbar's tray.", w, b.S(34), stacked, &c);
    b.Segs(L"style:", c.x, c.y, items, m.iconStyle, 0);
}

void PageDiagnostics(Page& p) {
    B& b = p.b;
    RectF c;
    float w1 = b.m.Width(L"Refresh now", 13) + b.S(40), w2 = b.m.Width(L"Run diagnostics", 13) + b.S(40), w3 = b.m.Width(L"Exit Juice", 13) + b.S(40);
    p.Row(L"Refresh", L"Ask every device for its battery again.", w1, b.S(36), false, &c, false);
    b.Button(L"act:refresh", c, L"Refresh now", 0);
    p.Row(L"Diagnostics", L"Write a report of what Juice found, for when a device is missing.", w2, b.S(36), false, &c);
    b.Button(L"act:diag", c, L"Run diagnostics", 0);
    p.Row(L"Exit", L"Closes Juice, the widget and the taskbar icons.", w3, b.S(36), false, &c);
    b.Button(L"act:exit", c, L"Exit Juice", 3);
    p.Row(L"About", L"Juice " + st.model.version + L", built on DrinkUIKit.", 0, 0, false, nullptr);
    if (st.stats && !st.statsText.empty()) {
        std::wstring text = st.statsText;
        RectF r{ p.x0, p.y, p.x1 - p.x0, b.S(26) };
        b.Add(r, HashS(121, text), [=](const Ui& u) { u.Text(text, r, u.L.dim, 11.5f); });
        p.y += b.S(30);
    }
}

// ================================================================== the colour dialog

void BuildPicker(B& b) {
    float s = st.s;
    float W = (float)st.W, H = (float)st.H;
    float kW = W / s, kH = H / s;
    float width = std::min(460.f, kW - 16);
    float svh = std::max(80.f, std::min(200.f, kH - 16 - 222));
    float height = 222 + svh;
    float x = (kW - width) / 2, y = std::max(8.f, (kH - height) / 2);
    RectF r{ x * s, y * s, width * s, height * s };
    float ix = r.x + 24 * s, iw = (width - 48) * s;
    b.body = false;
    b.layer = 1;
    b.Hit(L"pick.shield", { 0, 0, W, H }, 0, false);
    b.layer = 2;
    b.Hit(L"pick.panel", r, 18 * s, false);
    b.layer = 3;
    RectF sv{ ix, r.y + 58 * s, iw - 44 * s, svh * s }, bar{ ix + iw - 30 * s, sv.y, 30 * s, svh * s };
    float row = sv.B() + 14 * s;
    RectF both{ ix, row, 96 * s, 36 * s };
    st.hexBox = { ix + 108 * s, row, 140 * s, 36 * s };
    RectF hexBox = st.hexBox;
    float sy = row + 48 * s, cell = iw / (float)AccentSwatches().size();
    float by = sy + 42 * s;
    RectF cancel{ ix + iw - 208 * s, by, 98 * s, 36 * s }, ok{ ix + iw - 98 * s, by, 98 * s, 36 * s };

    // everything of the dialog is one command: it repaints as a whole while the colour changes
    b.Add({ 0, 0, W, H }, (uint64_t)PickColour() * 31 + st.pickOpen, [=](const Ui& u) {
        const Look& L = u.L;
        float a = st.anim.To("pk.a", st.pickOpen ? 1.f : 0.f, 180, st.now);
        if (a <= .001f) return;
        u.g.FillRect({ 0, 0, W, H }, ui::AlphaMul(Argb(255, 0, 0, 0), .59f * a));
        float k = .965f + .035f * a;
        RectF panel = r;
        panel.y += (1 - a) * 8 * u.s;
        float dy = panel.y - r.y;
        u.g.ScaleAbout(panel.CX(), panel.CY(), k);
        u.Halo(panel, 18 * u.s, Argb(255, 0, 0, 0), .6f * a);
        u.g.Fill(panel, 18 * u.s, ui::AlphaMul(L.raised, a));
        u.g.Stroke(panel, 18 * u.s, ui::AlphaMul(L.edge, a), u.s);
        auto at = [&](RectF q) { q.y += dy; return q; };
        u.Text(L"Pick a colour", at({ ix, r.y + 16 * u.s, iw, 28 * u.s }), ui::AlphaMul(L.text, a), 15, true);
        // the saturation / brightness square and the hue strip, drawn once per hue and size
        int pw = std::max(2, (int)sv.w), ph = std::max(2, (int)sv.h);
        static std::unique_ptr<Image> svImg, hueImg;
        static int svHue = -1, svW = 0, svH = 0;
        int hq = (int)st.hue;
        if (!svImg || hq != svHue || pw != svW || ph != svH) {
            svImg.reset(new Image(pw, ph));
            hueImg.reset(new Image(1, ph));
            for (int yy = 0; yy < ph; yy++) {
                uint32_t* rowp = (uint32_t*)((uint8_t*)svImg->px + (size_t)yy * svImg->stride);
                for (int xx = 0; xx < pw; xx++) rowp[xx] = HsvToRgb((float)hq, xx / (float)(pw - 1), 1 - yy / (float)(ph - 1));
                *(uint32_t*)((uint8_t*)hueImg->px + (size_t)yy * hueImg->stride) = HsvToRgb(yy / (float)(ph - 1) * 359.9f, 1, 1);
            }
            svHue = hq, svW = pw, svH = ph;
        }
        RectF svd = at(sv), bard = at(bar);
        u.g.Save();
        u.g.ClipRound(svd, 10 * u.s);
        u.g.Copy(*svImg, svd.x, svd.y);
        u.g.Restore();
        u.g.StrokeV(svd.Inset(.5f), 10 * u.s, Argb(46, 255, 255, 255), Argb(12, 255, 255, 255), 1);
        u.g.Save();
        u.g.ClipRound(bard, 8 * u.s);
        for (int xx = 0; xx < (int)bard.w; xx++) u.g.Copy(*hueImg, std::round(bard.x) + xx, std::round(bard.y));   // one column, repeated
        u.g.Restore();
        u.g.StrokeV(bard.Inset(.5f), 8 * u.s, Argb(46, 255, 255, 255), Argb(12, 255, 255, 255), 1);
        RectF ring{ svd.x + st.sat * svd.w - 7 * u.s, svd.y + (1 - st.val) * svd.h - 7 * u.s, 14 * u.s, 14 * u.s };
        u.g.Stroke(ring, 7 * u.s, Argb(160, 0, 0, 0), 3.5f * u.s);
        u.g.Stroke(ring, 7 * u.s, Argb(255, 255, 255, 255), 1.8f * u.s);
        RectF knob{ bard.x - 3 * u.s, bard.y + st.hue / 360 * bard.h - 3.5f * u.s, bard.w + 6 * u.s, 7 * u.s };
        u.g.Fill(knob, 3.5f * u.s, Argb(255, 255, 255, 255));
        u.g.Stroke(knob, 3.5f * u.s, Argb(140, 0, 0, 0), u.s);
        // old | new
        RectF bo = at(both);
        u.g.Fill(bo, 8 * u.s, PickColour());
        u.g.Save();
        u.g.ClipRect({ bo.x, bo.y, bo.w / 2, bo.h });
        u.g.Fill(bo, 8 * u.s, st.pickOld);
        u.g.Restore();
        u.g.StrokeV(bo.Inset(.5f), 8 * u.s, Argb(56, 255, 255, 255), Argb(14, 255, 255, 255), 1);
        float f = st.anim.To("field.hex", st.hexEdit && GetFocus() == st.hexEdit ? 1.f : 0.f, 220, st.now);
        u.Field(at(hexBox), f, 0);
        for (size_t i = 0; i < AccentSwatches().size(); i++) {
            std::wstring id = L"pick.s" + std::to_wstring(i);
            float ring2 = st.anim.To(Key(id) + ".r", AccentSwatches()[i] == (PickColour() | 0xFF000000u) ? 1.f : 0.f, 200, st.now);
            RectF cc{ ix + i * cell, sy + dy, cell, 30 * u.s };
            u.Swatch(cc.CX(), cc.CY(), std::min(cell / 2 - 4 * u.s, 10 * u.s), AccentSwatches()[i], FxOf(id), ring2, false);
        }
        u.Button(at(cancel), L"Cancel", 0, FxOf(L"pick.cancel"));
        u.Button(at(ok), L"OK", 1, FxOf(L"pick.ok"));
        u.g.Restore();
    });
    b.Hit(L"pick.sv", sv, 10 * s, true, true);
    b.Hit(L"pick.hue", bar, 8 * s, true, true);
    b.Hit(L"pick.old", { both.x, both.y, both.w / 2, both.h }, 8 * s);
    for (size_t i = 0; i < AccentSwatches().size(); i++) b.Hit(L"pick.s" + std::to_wstring(i), { ix + i * cell, sy, cell, 30 * s }, 15 * s);
    b.Hit(L"pick.cancel", cancel, cancel.h / 2);
    b.Hit(L"pick.ok", ok, ok.h / 2);
    b.layer = 0;
}

}  // namespace

const wchar_t* SectionName(int i) { return i >= 0 && i < kSections ? kNames[i] : L""; }

void Build() {
    st.cmds.clear();
    st.hits.clear();
    st.hexBox = st.editBox = {};
    float s = st.s;
    float W = (float)st.W, H = (float)st.H;
    st.navR = { 0, 0, st.navShown * s, H };
    float m = 24 * s;
    st.cardR = { st.navR.w + m, m, std::max(10.f, W - st.navR.w - 2 * m), std::max(10.f, H - 2 * m) };
    st.bodyR = { st.cardR.x + 1, st.cardR.y + 72 * s, std::max(0.f, st.cardR.w - 2), std::max(0.f, st.cardR.h - 72 * s - 12 * s) };

    Image probe(2, 2);
    Paint pg(probe);
    B b(pg, AppLook(), s);

    // the side list
    BuildNav(b);

    // the content card with its title, then the rows inside the scrolling list
    RectF card = st.cardR, body = st.bodyR;
    int sec = st.section;
    b.Add(card.Inset(-2 * s), HashR(201, card), [=](const Ui& u) { u.Card(card, 0); });
    b.Text({ card.x + 28 * s, card.y + 22 * s, card.w - 56 * s, 34 * s }, kNames[sec], AppLook().text, 22, true, Align::Left);

    // list coordinates: x in window pixels, y from the top of the list
    b.body = true;
    float x0 = card.x + 28 * s, x1 = card.R() - 28 * s - 8 * s;
    Page p(b, x0, x1);
    switch (sec) {
        case kGeneral: PageGeneral(p); break;
        case kWidget: PageWidget(p); break;
        case kDevices: PageDevices(p); break;
        case kAlerts: PageAlerts(p); break;
        case kStartup: PageStartup(p); break;
        default: PageDiagnostics(p); break;
    }
    st.contentH = p.y + 16 * s;
    b.body = false;

    // the slim scroll bar of the list
    if (st.contentH > body.h + 1 && body.h > 40 * s) {
        RectF strip{ card.R() - 14 * s, body.y, 10 * s, body.h };
        b.Add(strip, 301, [=](const Ui& u) {
            float track = body.h - 8 * u.s, th = std::max(30 * u.s, track * body.h / st.contentH);
            float maxs = st.contentH - body.h;
            float t = maxs > 0 ? std::max(0.f, std::min(1.f, st.scroll / maxs)) : 0;
            u.g.Fill({ card.R() - 12 * u.s, body.y + 4 * u.s + (track - th) * t, 4 * u.s, th }, 2 * u.s, u.L.track);
        });
        b.Hit(L"scroll", strip, 4 * s, false, true);
    }
    if (st.pickOpen) BuildPicker(b);
}

// ---- the picture under everything: the canvas, the side list's fill and the corner light ----
void PaintBackdrop(Image& img, const RECT& r) {
    const Look& L = AppLook();
    auto fill = [&](int x0, int y0, int x1, int y1, ARGB c) {
        x0 = std::max(x0, (int)r.left), y0 = std::max(y0, (int)r.top), x1 = std::min(x1, (int)r.right), y1 = std::min(y1, (int)r.bottom);
        for (int y = y0; y < y1; y++) {
            uint32_t* row = (uint32_t*)((uint8_t*)img.px + (size_t)y * img.stride);
            for (int x = x0; x < x1; x++) row[x] = c;
        }
    };
    fill(r.left, r.top, r.right, r.bottom, L.bg);
    // the corner light: the kit's radial light, 80% of the long side, top right, drifting a little
    if (!Reduced()) {
        float W = (float)st.W, H = (float)st.H, s = st.s;
        float radius = std::max(W, H) * .8f, amp = 46 * s, cx = W * .98f, cy = -H * .04f;
        int w = (int)(radius + (W - cx) + amp) + 2, h = (int)std::min(radius + 2 * amp, H - cy + 2 * amp) + 2;
        float strength = st.anim.To("glow.s", L.glow, 600, st.now);
        auto ch = [&](const char* k, int to) { return (int)std::max(0.f, std::min(255.f, std::round(st.anim.To(k, (float)to, 500, st.now)))); };
        ARGB tint = Argb(255, ch("glow.r", gfx::R(L.accent)), ch("glow.g", gfx::G(L.accent)), ch("glow.b", gfx::B(L.accent)));
        st.light.Build(w, h, radius, amp, radius, L.bg, tint, strength);
        if (Image* li = st.light.Image()) {
            int ox = (int)std::lround(cx + amp * st.driftX - radius), oy = (int)std::lround(cy + amp * .7f * st.driftY - amp);
            int x0 = std::max((int)r.left, std::max(0, ox)), y0 = std::max((int)r.top, std::max(0, oy));
            int x1 = std::min((int)r.right, std::min(st.W, ox + li->w)), y1 = std::min((int)r.bottom, std::min(st.H, oy + li->h));
            for (int y = y0; y < y1; y++) {
                uint32_t* dst = (uint32_t*)((uint8_t*)img.px + (size_t)y * img.stride);
                const uint32_t* src = (const uint32_t*)((const uint8_t*)li->px + (size_t)(y - oy) * li->stride);
                if (x1 > x0) std::memcpy(dst + x0, src + (x0 - ox), (size_t)(x1 - x0) * 4);
            }
        }
    }
    // the side list is solid, with a hairline on its right
    int nw = (int)std::lround(st.navR.w);
    fill(0, 0, nw, st.H, L.nav);
    fill(nw, 0, nw + 1, st.H, L.border);
}

}  // namespace panel
