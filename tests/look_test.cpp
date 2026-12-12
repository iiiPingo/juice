// Checks for the look, the settings values Minibar writes, the Settings page layout and the focus-ring rule.
// Portable: builds with g++ on Linux (tests/run.sh, libgdiplus) and with Visual Studio (tests/run.cmd).
// Exit code 0 = all passed.
#include "view.h"

#include <cmath>
#include <cstdio>
#include <string>

using namespace gfx;

static int g_fail = 0, g_count = 0;
#define CHECK(cond, ...)                                  \
    do {                                                  \
        g_count++;                                        \
        if (!(cond)) {                                    \
            g_fail++;                                     \
            std::printf("FAIL %s:%d  ", __FILE__, __LINE__); \
            std::printf(__VA_ARGS__);                     \
            std::printf("\n");                            \
        }                                                 \
    } while (0)

static PanelModel SampleModel() {
    PanelModel m;
    auto add = [&](const wchar_t* key, const wchar_t* name, Kind k, int pct, const wchar_t* via) {
        DevRow d;
        d.key = key;
        d.name = name;
        d.kind = k;
        d.percent = pct;
        d.via = via;
        m.devices.push_back(d);
    };
    add(L"a", L"Anas's AirPods Pro with a really long name here", Kind::Earbuds, 64, L"Bluetooth");
    add(L"b", L"Arctis Nova Pro Wireless", Kind::Headset, 100, L"2.4 GHz receiver");
    add(L"c", L"G Pro X Superlight 2", Kind::Mouse, 18, L"Lightspeed receiver");
    m.devices[2].hidden = true;
    m.version = L"1.5.0";
    return m;
}

int main() {
    if (!Startup()) {
        std::printf("GDI+ did not start\n");
        return 1;
    }
    // ---- settings values ----
    CHECK(ParseTheme(L"OLED ") == ThemeMode::Oled, "theme oled");
    CHECK(ParseTheme(L"Light") == ThemeMode::Light, "theme light");
    CHECK(ParseTheme(L"purple") == ThemeMode::Dark, "theme junk -> dark");
    CHECK(ParseTheme(nullptr) == ThemeMode::Dark, "theme null -> dark");
    ARGB c = 0;
    CHECK(ParseAccent(L"#5fd068", c) && (c & 0xFFFFFF) == 0x5FD068, "accent lower case");
    CHECK(ParseAccent(L"FF5C9E", c) && (c & 0xFFFFFF) == 0xFF5C9E, "accent without #");
    CHECK(!ParseAccent(L"", c), "empty accent = default");
    CHECK(!ParseAccent(L"#12345", c) && !ParseAccent(L"#GG0000", c), "junk accent rejected");
    CHECK(AccentHex(Argb(255, 0x5F, 0xD0, 0x68)) == L"#5FD068", "accent written upper case (Minibar's form)");
    CHECK(ParseZoom(L"125") == 125 && ParseZoom(L"130") == 125 && ParseZoom(L"110%") == 110, "zoom snaps");
    CHECK(ParseZoom(L"abc") == 100 && ParseZoom(L"999") == 100 && ParseZoom(L"") == 100, "zoom junk -> 100");
    CHECK(AccentPresets().front().color == kJuiceGreen, "Juice green first");

    // ---- readable text in every theme with every accent ----
    for (int t = 0; t < 3; t++)
        for (auto& p : AccentPresets()) {
            Look L = MakeLook((ThemeMode)t, p.color);
            ARGB page = Over(Over(Argb(255, 0, 0, 0), L.canvasTop), L.card);
            CHECK(Contrast(L.text, page) >= 7.0f, "text contrast theme %d", t);
            CHECK(Contrast(L.sub, page) >= 4.5f, "sub contrast theme %d", t);
            CHECK(Contrast(L.dim, page) >= 3.0f, "dim contrast theme %d", t);
            CHECK(Contrast(L.accentText, page) >= 3.0f, "accent text contrast theme %d accent %ls", t, p.name);
            CHECK(Contrast(L.ink, Over(page, L.accent)) >= 3.0f, "text on accent theme %d accent %ls", t, p.name);
            CHECK(Contrast(L.low, page) >= 3.0f && Contrast(L.warn, page) >= 3.0f && Contrast(L.charge, page) >= 3.0f,
                  "battery tones theme %d", t);
        }

    // ---- Settings layout: every control inside the one centred column, nothing overlapping ----
    for (int t = 0; t < 3; t++)
        for (float dpi : { 1.0f, 1.5f })
            for (int zoom : ZoomSteps())
                for (int logicalW : { 420, 520, 620, 900 }) {
                    float s = dpi * zoom / 100.f;
                    float width = logicalW * dpi;
                    PanelModel m = SampleModel();
                    m.theme = (ThemeMode)t;
                    m.zoom = zoom;
                    m.editing = (logicalW == 520) ? L"b" : L"";
                    Look L = MakeLook(m.theme, kJuiceGreen);
                    PanelVisual v;
                    std::vector<Hit> hits;
                    float h = PanelPage(m, L, width, s, nullptr, &hits, v);
                    CHECK(h > 0 && !hits.empty(), "page lays out");
                    float colW = std::min(width - 40 * s, 560 * s), colX = (width - colW) / 2;
                    for (auto& hit : hits) {
                        CHECK(hit.r.x >= colX - 0.5f && hit.r.R() <= colX + colW + 0.5f,
                              "%ls outside the column at zoom %d width %d dpi %.1f (%.1f..%.1f vs %.1f..%.1f)", hit.tag.c_str(), zoom, logicalW,
                              dpi, hit.r.x, hit.r.R(), colX, colX + colW);
                        CHECK(hit.r.w > 4 && hit.r.h > 4, "%ls has a size", hit.tag.c_str());
                    }
                    for (size_t i = 0; i < hits.size(); i++)
                        for (size_t j = i + 1; j < hits.size(); j++) {
                            const RectF &a = hits[i].r, &b = hits[j].r;
                            float ox = std::min(a.R(), b.R()) - std::max(a.x, b.x), oy = std::min(a.B(), b.B()) - std::max(a.y, b.y);
                            bool swatches = hits[i].tag.rfind(L"accent:", 0) == 0 && hits[j].tag.rfind(L"accent:", 0) == 0;
                            CHECK(swatches || ox <= 0.5f || oy <= 0.5f, "%ls overlaps %ls at zoom %d width %d", hits[i].tag.c_str(),
                                  hits[j].tag.c_str(), zoom, logicalW);
                        }
                    if (!m.editing.empty()) CHECK(v.editBox.w > 60 * s && v.editBox.R() <= colX + colW + 0.5f, "rename field fits");
                }

    // ---- centred text: words in buttons and pills sit in the middle of their box, by their letters ----
    // (GDI+'s own vertical centring uses the font's line box, which put Lexend about 6% of an em low on Windows)
    for (float px : { 10.0f, 12.5f, 15.0f, 18.75f, 22.0f })
        for (const wchar_t* word : { L"Rename", L"Save", L"OK", L"100%", L"25%", L"ZOOM" }) {   // no tall letters (d, h, l): centred by the capitals
            int W = 220, Hh = (int)std::ceil(px * 2.6f);
            Image img(W, Hh);
            {
                Paint g(img);
                TextOpts o;
                o.align = Align::Center;
                Font f(false, px);
                g.Text(word, f, { 0, 0, (float)W, (float)Hh }, Argb(255, 255, 255, 255), o);
            }
            int top = -1, bottom = -1, left = W, right = -1;
            for (int y = 0; y < Hh; y++)
                for (int x = 0; x < W; x++)
                    if (img.Alpha(x, y) > 100) {
                        if (top < 0) top = y;
                        bottom = y + 1;
                        left = std::min(left, x);
                        right = std::max(right, x + 1);
                    }
            CHECK(top >= 0, "%ls drawn at %.1f px", word, px);
            if (top < 0) continue;
            float cy = (top + bottom) / 2.f, cxx = (left + right) / 2.f;
            CHECK(std::fabs(cy - Hh / 2.f) <= 0.75f, "%ls at %.1f px: ink middle %.2f, box middle %.2f", word, px, cy, Hh / 2.f);
            CHECK(std::fabs(cxx - W / 2.f) <= 1.0f, "%ls at %.1f px: ink centre %.2f, box centre %.2f", word, px, cxx, W / 2.f);
        }

    // ---- one right edge: every row control ends at the card's inner edge (18 px in) at every zoom ----
    for (float dpi : { 1.0f, 1.5f })
        for (int zoom : ZoomSteps())
            for (int logicalW : { 420, 620, 900 }) {
                float s = dpi * zoom / 100.f, width = logicalW * dpi;
                PanelModel m = SampleModel();
                Look L = MakeLook(m.theme, kJuiceGreen);
                PanelVisual v;
                std::vector<Hit> hits;
                PanelPage(m, L, width, s, nullptr, &hits, v);
                float colW = std::min(width - 40 * s, 560 * s), colX = (width - colW) / 2;
                float edge = colX + colW - 18 * s;
                bool narrowDevices = colW - 36 * s < 400 * s;
                auto rightOf = [&](const std::wstring& tag) {
                    for (auto& h : hits)
                        if (h.tag == tag) return h.r.R();
                    return -1.f;
                };
                auto lastOf = [&](const std::wstring& base) {
                    float r = -1;
                    for (auto& h : hits)
                        if (h.tag.rfind(base, 0) == 0) r = std::max(r, h.r.R());
                    return r;
                };
                for (const wchar_t* t : { L"widget", L"ontop", L"names", L"smooth", L"autostart" })
                    CHECK(std::fabs(rightOf(t) - edge) <= 0.6f, "%ls switch ends at %.1f, edge %.1f (zoom %d width %d)", t, rightOf(t), edge, zoom, logicalW);
                CHECK(std::fabs(lastOf(L"theme:") - edge) <= 0.6f, "theme cards end at the edge (zoom %d width %d)", zoom, logicalW);
                CHECK(std::fabs(lastOf(L"accent:") - edge) <= 0.6f, "accent row ends at the edge: %.1f vs %.1f (zoom %d width %d)", lastOf(L"accent:"), edge, zoom, logicalW);
                for (const wchar_t* b : { L"zoom:", L"style:", L"alert:" })
                    CHECK(std::fabs(lastOf(b) - (edge - 2 * s)) <= 0.6f, "%ls choices end at the edge: %.1f vs %.1f (zoom %d width %d)", b, lastOf(b), edge - 2 * s, zoom, logicalW);
                if (!narrowDevices)
                    for (const wchar_t* b : { L"hide:a", L"hide:b", L"show:c" })
                        CHECK(std::fabs(rightOf(b) - edge) <= 0.6f, "%ls button ends at the edge (zoom %d width %d)", b, zoom, logicalW);
            }

    // ---- the custom colour sheet: inside the window, nothing behind it can be clicked, colours round-trip ----
    for (float s : { 1.0f, 1.5f })
        for (int vw : { 420, 620 }) {
            PanelModel m = SampleModel();
            m.pick.open = true;
            RgbToHsv(Argb(255, 0x2E, 0xC4, 0xB6), m.pick.hue, m.pick.sat, m.pick.val);
            Look L = MakeLook(ThemeMode::Dark, kJuiceGreen);
            Image img(vw, 560);
            std::vector<Hit> hits;
            PanelVisual v;
            float ch = 0;
            PaintPanel(img, m, L, s, hits, v, ch);
            bool onlyPicker = !hits.empty();
            for (auto& h : hits) {
                onlyPicker &= h.tag.rfind(L"pick:", 0) == 0;
                CHECK(h.r.x >= -0.5f && h.r.R() <= vw + 0.5f && h.r.y >= -0.5f && h.r.B() <= 560.5f, "%ls inside the window", h.tag.c_str());
            }
            CHECK(onlyPicker, "only the sheet takes clicks while it is open");
            CHECK(v.hexBox.w > 60 && v.pickSV.w > 100 && v.pickHue.h > 100, "sheet lays out its field, square and strip");
        }
    // ---- scrolling from the kept page picture: same layout, same hits, the same pixels but for text edges ----
    for (ThemeMode mode : { ThemeMode::Dark, ThemeMode::Light })
        for (float s : { 1.0f, 1.5f }) {
            PanelModel m = SampleModel();
            Look L = MakeLook(mode, kJuiceGreen);
            int vw = (int)(620 * s), vh = (int)(560 * s);
            Image direct(vw, vh), fast(vw, vh);
            std::vector<Hit> h1, h2;
            PanelVisual v1, v2;
            v1.scrollY = v2.scrollY = 200 * s;
            v2.fast = true;
            float c1 = 0, c2 = 0;
            PaintPanel(direct, m, L, s, h1, v1, c1);
            PaintPanel(fast, m, L, s, h2, v2, c2);
            CHECK(v2.usedCache, "a scroll frame comes from the kept picture (scale %.1f)", s);
            CHECK(!v1.usedCache, "a resting frame is drawn straight");
            CHECK(std::fabs(c1 - c2) < 0.01f && v1.scrollY == v2.scrollY, "same content height and offset (%.1f vs %.1f)", c1, c2);
            bool sameHits = h1.size() == h2.size();
            for (size_t i = 0; sameHits && i < h1.size(); i++)
                sameHits = h1[i].tag == h2[i].tag && std::fabs(h1[i].r.x - h2[i].r.x) < 0.01f && std::fabs(h1[i].r.y - h2[i].r.y) < 0.01f;
            CHECK(sameHits, "same click targets while scrolling (scale %.1f)", s);
            long differ = 0;
            for (int y = 0; y < vh; y++)
                for (int x = 0; x < vw; x++) {
                    uint32_t a = direct.At(x, y), b = fast.At(x, y);
                    int d = 0;
                    for (int sh = 0; sh < 24; sh += 8) d = std::max(d, std::abs((int)((a >> sh) & 255) - (int)((b >> sh) & 255)));
                    if (d > 2) differ++;
                }
            double share = (double)differ / ((double)vw * vh);
            CHECK(share < 0.06, "kept picture matches the drawn page but for text edges (%.2f%% differ, scale %.1f)", share * 100, s);
            v2.modelGen++;
            PaintPanel(fast, m, L, s, h2, v2, c2);
            CHECK(v2.usedCache, "a changed model redraws the kept picture");
        }
    DropPanelCache();

    for (ARGB c : { kJuiceGreen, Argb(255, 0x2E, 0xC4, 0xB6), Argb(255, 0xFF, 0x5C, 0x9E), Argb(255, 0x80, 0x80, 0x80), Argb(255, 0, 0, 0) }) {
        float h, sa, va;
        RgbToHsv(c, h, sa, va);
        ARGB back = HsvToRgb(h, sa, va);
        CHECK((back & 0xFFFFFF) == (c & 0xFFFFFF), "colour %06X round-trips (got %06X)", c & 0xFFFFFF, back & 0xFFFFFF);
    }
    CHECK(PresetIndex(kJuiceGreen) == 0 && PresetIndex(Argb(255, 1, 2, 3)) < 0, "preset lookup");

    // ---- widget: grows with scale, never smaller than its content ----
    {
        WidgetModel m;
        m.anyKnown = true;
        DevRow d;
        d.key = L"x";
        d.name = L"Mouse";
        d.kind = Kind::Mouse;
        d.percent = 50;
        m.rows.push_back(d);
        int w1, h1, w2, h2;
        WidgetSize(m, 1.0f, w1, h1);
        WidgetSize(m, 1.5f, w2, h2);
        CHECK(w2 > w1 && h2 > h1, "widget scales");
        CHECK(std::abs(w2 - (int)std::lround(w1 * 1.5f)) <= 2, "widget scales evenly (%d vs %d)", w2, w1);
    }

    // ---- focus rings only after the keyboard ----
    {
        KeyMode k;
        CHECK(!k.on, "off at start");
        k.Key('A', false, false);
        CHECK(!k.on, "letters don't show rings");
        k.Key(0x25, true, false);
        CHECK(!k.on, "Alt + arrow doesn't");
        k.Key(0x09, false, true);
        CHECK(!k.on, "Win + Tab doesn't");
        k.Key(0x09, false, false);
        CHECK(k.on, "Tab does");
        k.Mouse();
        CHECK(!k.on, "a mouse press hides them");
        k.Key(0x28, false, false);
        CHECK(k.on, "arrow does");
    }

    // ---- the right-click menu: every row fits, nothing overlaps, the right row answers the pointer ----
    for (float sc : { 1.0f, 1.25f, 1.5f, 2.0f }) {
        std::vector<MenuItem> items;
        auto add = [&](const wchar_t* t, int id, bool sep = false, bool en = true) {
            MenuItem m;
            m.text = t;
            m.id = id;
            m.separator = sep;
            m.enabled = en;
            items.push_back(m);
        };
        add(L"Open Juice", 100);
        items.back().bold = true;
        add(L"", 0, true);
        add(L"Show widget", 101);
        add(L"Keep widget on top", 102);
        add(L"Devices", 0);
        add(L"x", 1000);
        items[4].sub = { items.back() };
        items.pop_back();
        add(L"", 0, true);
        add(L"Refresh now", 103);
        add(L"Diagnostics...", 104, false, false);
        MenuLayout l = LayoutMenu(items, sc);
        CHECK(l.rows.size() == items.size(), "a row per item");
        CHECK(l.card.x > 0 && l.card.y > 0 && l.card.R() <= l.w && l.card.B() <= l.h, "card inside its picture at %.2f", sc);
        for (size_t i = 0; i < items.size(); i++) {
            const RectF& r = l.rows[i];
            CHECK(r.x >= l.card.x && r.R() <= l.card.R() + 0.01f && r.y >= l.card.y && r.B() <= l.card.B() + 0.01f, "row %d inside the card at %.2f", (int)i, sc);
            if (i) CHECK(r.y >= l.rows[i - 1].B() - 0.01f, "rows don't overlap (%d) at %.2f", (int)i, sc);
            int at = MenuItemAt(l, items, r.CX(), r.CY());
            if (items[i].separator) CHECK(at == -1, "a separator answers nothing");
            else CHECK(at == (int)i, "row %d answers its middle at %.2f (got %d)", (int)i, sc, at);
            if (!items[i].separator) CHECK(r.h >= 30 * sc, "rows are tall enough to hit (%d)", (int)i);
        }
        CHECK(MenuItemAt(l, items, 1, 1) == -1, "the shadow answers nothing");
        CHECK(l.card.w >= 184 * sc - 1, "menu at least its minimum width");
        Image img(l.w, l.h);
        Look L = MakeLook(ThemeMode::Dark, kJuiceGreen);
        PaintMenu(img, l, items, L, sc, 2, -1);
        CHECK(img.Alpha(0, 0) == 0, "corner of the shadow margin stays see-through");
        CHECK(img.Alpha((int)l.card.CX(), (int)l.card.CY()) == 255, "the card is solid");
    }

    std::printf("%d checks, %d failed\n", g_count, g_fail);
    return g_fail ? 1 : 0;
}
