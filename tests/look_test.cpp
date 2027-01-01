// Checks for the look (OLED and Dark only), the settings values Minibar writes, the widget's click and drag rules,
// the widget drawing and the focus-ring rule. Portable: Visual Studio (tests/run.cmd) or g++ with libgdiplus.
// Exit code 0 = all passed.
#include "view.h"
#include "gesture.h"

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

static int Opaque(Image& img) {
    int n = 0;
    for (int y = 0; y < img.h; y++)
        for (int x = 0; x < img.w; x++)
            if ((img.At(x, y) >> 24) > 200) n++;
    return n;
}

int main() {
    setvbuf(stdout, nullptr, _IONBF, 0);
    if (!Startup()) {
        std::printf("GDI+ did not start\n");
        return 1;
    }
    // ---- theme: OLED is the default, Light is gone ----
    CHECK(ParseTheme(L"OLED ") == ThemeMode::Oled, "theme oled");
    CHECK(ParseTheme(L"dark") == ThemeMode::Dark, "theme dark");
    CHECK(ParseTheme(L"Light") == ThemeMode::Dark, "Minibar's light falls back to dark");
    CHECK(ParseTheme(L"purple") == ThemeMode::Oled, "junk -> OLED");
    CHECK(ParseTheme(nullptr) == ThemeMode::Oled, "missing -> OLED");
    CHECK(std::wstring(ThemeName(ThemeMode::Oled)) == L"oled" && std::wstring(ThemeName(ThemeMode::Dark)) == L"dark", "names");

    // ---- the palette is the kit's ----
    Look o = MakeLook(ThemeMode::Oled, kDefaultAccent), d = MakeLook(ThemeMode::Dark, kDefaultAccent);
    CHECK((o.bg & 0xFFFFFF) == 0x000000 && (o.card & 0xFFFFFF) == 0x0C0C0E && (o.border & 0xFFFFFF) == 0x222227, "OLED palette");
    CHECK((d.bg & 0xFFFFFF) == 0x1C1C1E && (d.card & 0xFFFFFF) == 0x252528, "Dark palette");
    CHECK(o.glow > d.glow, "OLED light is stronger");
    CHECK((kDefaultAccent & 0xFFFFFF) == 0xF2C14E, "default accent is the kit's gold");
    CHECK(Contrast(o.accentText, o.card) >= 4.5f && Contrast(o.text, o.card) >= 7.f, "readable on the card");
    CHECK(AccentSwatches().size() == 11 && SwatchIndex(kDefaultAccent) == 0, "kit swatches");

    // ---- accent and zoom values ----
    ARGB c = 0;
    CHECK(ParseAccent(L"#5fd068", c) && (c & 0xFFFFFF) == 0x5FD068, "accent lower case");
    CHECK(ParseAccent(L"FF5C9E", c) && (c & 0xFFFFFF) == 0xFF5C9E, "accent without #");
    CHECK(!ParseAccent(L"", c) && !ParseAccent(L"#12345", c) && !ParseAccent(L"#GG0000", c), "junk accent rejected");
    CHECK(AccentHex(Argb(255, 0x5F, 0xD0, 0x68)) == L"#5FD068", "accent written upper case (Minibar's form)");
    CHECK(ParseZoom(L"130") == 130 && ParseZoom(L"133") == 130 && ParseZoom(L"110%") == 110, "zoom snaps");
    CHECK(ParseZoom(L"abc") == 100 && ParseZoom(L"999") == 100 && ParseZoom(L"") == 100, "zoom junk -> 100");
    CHECK(ZoomStep(100, 1) == 110 && ZoomStep(100, -1) == 90 && ZoomStep(200, 1) == 200 && ZoomStep(80, -1) == 80, "zoom steps stay in range");
    float h, s, v;
    RgbToHsv(Argb(255, 0xF2, 0xC1, 0x4E), h, s, v);
    CHECK((HsvToRgb(h, s, v) & 0xFFFFFF) == 0xF2C14E, "hsv round trip");

    // ---- the widget's mouse rules (the 1.6.2 bug: a caption drag swallowed every click) ----
    {
        Gesture g;
        g.Press(100, 100, 4);
        CHECK(!g.Move(101, 101), "a tremor is not a drag");
        CHECK(g.Release() == Gesture::End::Click, "press and release in place = click");
        g.Press(100, 100, 4);
        CHECK(g.Move(100, 104), "4 px = drag");
        CHECK(g.Move(100, 100), "stays a drag once started, even back at the start");
        CHECK(g.Release() == Gesture::End::Drag, "a drag never ends in a click");
        CHECK(g.Release() == Gesture::End::None, "a second release does nothing (no double fire)");
        g.Press(5, 5, 4);
        g.Cancel();
        CHECK(g.Release() == Gesture::End::None, "capture lost = nothing");
        CHECK(!g.Move(500, 500), "moving without a press is nothing");
    }

    // ---- the widget draws in every style ----
    {
        WidgetModel m;
        auto add = [&](const wchar_t* key, const wchar_t* name, Kind k, int pct) {
            DevRow r;
            r.key = key;
            r.name = name;
            r.kind = k;
            r.percent = pct;
            m.rows.push_back(r);
        };
        add(L"a", L"Anas's headphones with a long name here", Kind::Headphones, 60);
        add(L"b", L"Mouse", Kind::Mouse, 76);
        m.anyKnown = true;
        for (WidgetStyle st : { WidgetStyle::Pill, WidgetStyle::Compact, WidgetStyle::Full })
            for (float scale : { 1.f, 1.5f, 2.f }) {
                m.style = st;
                int w = 0, hh = 0;
                WidgetSize(m, scale, w, hh);
                CHECK(w > 40 && hh > 20 && w < 1200 && hh < 1200, "size %d x %d", w, hh);
                Image img(w, hh);
                PaintWidget(img, m, o, scale, {}, true);
                CHECK(Opaque(img) > 200, "style %d at %.1f draws something", (int)st, scale);
                CHECK((img.At(0, 0) >> 24) < 40, "corner stays see-through");
            }
        m.rows.clear();
        m.anyKnown = false;
        int w = 0, hh = 0;
        WidgetSize(m, 1.f, w, hh);
        CHECK(w > 40 && hh > 20, "empty widget still has a size");
        CHECK(ParseWidgetStyle(0) == WidgetStyle::Pill && ParseWidgetStyle(1) == WidgetStyle::Compact && ParseWidgetStyle(2) == WidgetStyle::Full &&
                  ParseWidgetStyle(9) == WidgetStyle::Pill,
              "widget style values");
    }

    // ---- the Full look has room for "100%" (1.7.0 showed "100...") ----
    for (float scale : { 1.f, 1.25f, 1.5f, 2.f }) {
        Image probe(2, 2);
        Paint p(probe);
        ui::Ui u{ p, o, scale };
        CHECK(FullPctWidth(u) >= u.Width(L"100%", 15, true) + 3.9f * scale, "100%% fits at %.2f", scale);
    }

    // ---- focus outline only after the keyboard ----
    {
        KeyMode k;
        CHECK(!k.on, "off at start");
        k.Key(0x41, false, false);
        CHECK(!k.on, "a letter does not turn it on");
        k.Key(0x09, false, false);
        CHECK(k.on, "Tab turns it on");
        k.Mouse();
        CHECK(!k.on, "a mouse press turns it off");
        k.Key(0x09, true, false);
        k.Key(0x25, false, true);
        CHECK(!k.on, "Alt-Tab and Win+arrows do not");
    }

    Shutdown();
    std::printf("%d checks, %d failed\n", g_count, g_fail);
    return g_fail ? 1 : 0;
}
