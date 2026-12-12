// Render check: draws the widget, the Settings window and the tray icons with Juice's own drawing code and
// saves them as PNG files, so the look can be checked without Windows. Linux build (libgdiplus):
//   g++ -std=c++17 -O1 -Isrc tests/render.cpp src/gfx.cpp src/look.cpp src/glyphs.cpp src/view.cpp -lgdiplus -o render
//   ./render out_dir [font_dir]
// Lexend is picked up from the installed fonts (copy res/fonts/*.ttf to ~/.local/share/fonts first).
#include "../src/view.h"

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

using namespace gfx;

namespace {

uint32_t Crc(const uint8_t* p, size_t n, uint32_t c = 0xFFFFFFFFu) {
    static uint32_t t[256];
    static bool init = false;
    if (!init) {
        for (uint32_t i = 0; i < 256; i++) {
            uint32_t k = i;
            for (int j = 0; j < 8; j++) k = k & 1 ? 0xEDB88320u ^ (k >> 1) : k >> 1;
            t[i] = k;
        }
        init = true;
    }
    for (size_t i = 0; i < n; i++) c = t[(c ^ p[i]) & 255] ^ (c >> 8);
    return c;
}

void Be32(std::vector<uint8_t>& v, uint32_t x) {
    for (int i = 3; i >= 0; i--) v.push_back((uint8_t)(x >> (i * 8)));
}

void Chunk(FILE* f, const char* type, const std::vector<uint8_t>& data) {
    std::vector<uint8_t> b;
    Be32(b, (uint32_t)data.size());
    b.insert(b.end(), type, type + 4);
    b.insert(b.end(), data.begin(), data.end());
    uint32_t c = Crc(b.data() + 4, b.size() - 4) ^ 0xFFFFFFFFu;
    Be32(b, c);
    fwrite(b.data(), 1, b.size(), f);
}

// PNG with stored (uncompressed) deflate blocks: no zlib needed. Straight RGBA from premultiplied BGRA,
// laid over `matte` when it is opaque (so see-through corners show the page behind them).
bool SavePng(Image& img, const std::string& path, uint32_t matte = 0) {
    std::vector<uint8_t> raw;
    for (int y = 0; y < img.h; y++) {
        raw.push_back(0);
        for (int x = 0; x < img.w; x++) {
            uint32_t p = img.At(x, y);
            int a = p >> 24, r = (p >> 16) & 255, g = (p >> 8) & 255, b = p & 255;
            if (matte >> 24) {
                int inv = 255 - a;
                r = r + ((matte >> 16) & 255) * inv / 255;
                g = g + ((matte >> 8) & 255) * inv / 255;
                b = b + (matte & 255) * inv / 255;
                a = 255;
            } else if (a > 0 && a < 255) {
                r = r * 255 / a, g = g * 255 / a, b = b * 255 / a;
            }
            raw.push_back((uint8_t)std::min(255, r));
            raw.push_back((uint8_t)std::min(255, g));
            raw.push_back((uint8_t)std::min(255, b));
            raw.push_back((uint8_t)a);
        }
    }
    std::vector<uint8_t> z = { 0x78, 0x01 };
    size_t pos = 0;
    while (pos < raw.size() || pos == 0) {
        size_t n = std::min<size_t>(65535, raw.size() - pos);
        bool last = pos + n >= raw.size();
        z.push_back(last ? 1 : 0);
        z.push_back((uint8_t)(n & 255));
        z.push_back((uint8_t)(n >> 8));
        z.push_back((uint8_t)(~n & 255));
        z.push_back((uint8_t)((~n >> 8) & 255));
        z.insert(z.end(), raw.begin() + pos, raw.begin() + pos + n);
        pos += n;
        if (last) break;
    }
    uint32_t a = 1, b = 0;
    for (uint8_t c : raw) {
        a = (a + c) % 65521;
        b = (b + a) % 65521;
    }
    Be32(z, (b << 16) | a);
    FILE* f = fopen(path.c_str(), "wb");
    if (!f) return false;
    const uint8_t sig[] = { 137, 80, 78, 71, 13, 10, 26, 10 };
    fwrite(sig, 1, 8, f);
    std::vector<uint8_t> ihdr;
    Be32(ihdr, (uint32_t)img.w);
    Be32(ihdr, (uint32_t)img.h);
    ihdr.insert(ihdr.end(), { 8, 6, 0, 0, 0 });
    Chunk(f, "IHDR", ihdr);
    Chunk(f, "IDAT", z);
    Chunk(f, "IEND", {});
    fclose(f);
    return true;
}

std::vector<DevRow> SampleDevices() {
    std::vector<DevRow> v;
    DevRow buds;
    buds.key = L"bt:airpods";
    buds.name = L"Anas's AirPods Pro";
    buds.kind = Kind::Earbuds;
    buds.percent = 64;
    buds.buds = true;
    buds.left = 70, buds.right = 64, buds.box = 100;
    buds.boxChg = true;
    buds.via = L"Bluetooth";
    v.push_back(buds);
    DevRow head;
    head.key = L"ss:arctis";
    head.name = L"Arctis Nova Pro Wireless";
    head.kind = Kind::Headset;
    head.percent = 100;
    head.charging = true;
    head.tone = Tone::Charging;
    head.via = L"2.4 GHz base station";
    v.push_back(head);
    DevRow mouse;
    mouse.key = L"lg:gpro";
    mouse.name = L"G Pro X Superlight 2";
    mouse.kind = Kind::Mouse;
    mouse.percent = 18;
    mouse.tone = Tone::Low;
    mouse.via = L"Lightspeed receiver";
    v.push_back(mouse);
    DevRow kb;
    kb.key = L"lg:mx";
    kb.name = L"MX Keys Mini";
    kb.kind = Kind::Keyboard;
    kb.percent = 42;
    kb.tone = Tone::Warn;
    kb.via = L"Bolt receiver";
    v.push_back(kb);
    DevRow pad;
    pad.key = L"gs:pad";
    pad.name = L"GameSir Nova Lite";
    pad.kind = Kind::Gamepad;
    pad.percent = 77;
    pad.stale = true;
    pad.tone = Tone::Stale;
    pad.seen = L"last seen 12 min ago";
    pad.via = L"Bluetooth";
    v.push_back(pad);
    return v;
}

// The tray menu as Juice builds it (main.cpp's ShowMenu): Devices > a device > its three actions.
std::vector<MenuItem> SampleMenu() {
    auto item = [](const wchar_t* t, int id, bool checked = false, bool enabled = true) {
        MenuItem m;
        m.text = t;
        m.id = id;
        m.checked = checked;
        m.enabled = enabled;
        return m;
    };
    MenuItem sep;
    sep.separator = true;
    std::vector<MenuItem> v;
    v.push_back(item(L"Open Juice", 100));
    v.back().bold = true;
    v.push_back(sep);
    v.push_back(item(L"Show widget", 101, true));
    v.push_back(item(L"Keep widget on top", 102, true));
    MenuItem devices = item(L"Devices", 0);
    const wchar_t* names[] = { L"Anas's AirPods Pro", L"MX Master 3S", L"Xbox Wireless Controller", L"G Pro X Headset  (hidden)" };
    for (int i = 0; i < 4; i++) {
        MenuItem d = item(names[i], 0);
        d.sub.push_back(item(L"Hidden", 1000 + 3 * i, i == 3));
        d.sub.push_back(item(L"Rename...", 1001 + 3 * i));
        d.sub.push_back(item(L"Use original name", 1002 + 3 * i, false, i == 0));
        devices.sub.push_back(d);
    }
    v.push_back(devices);
    v.push_back(sep);
    v.push_back(item(L"Refresh now", 103));
    v.push_back(item(L"Diagnostics...", 104));
    v.push_back(sep);
    v.push_back(item(L"Exit", 105));
    return v;
}

// Lays one menu picture onto the sheet at (x, y) (its own see-through shadow blended over what is there).
void Blit(Image& sheet, Image& m, int x, int y) {
    for (int j = 0; j < m.h; j++)
        for (int i = 0; i < m.w; i++) {
            int sx = x + i, sy = y + j;
            if (sx < 0 || sy < 0 || sx >= sheet.w || sy >= sheet.h) continue;
            uint32_t p = m.At(i, j);
            uint32_t& d = sheet.At(sx, sy);
            int inv = 255 - (int)(p >> 24);
            auto ch = [&](int sh) { return (((p >> sh) & 255) + ((d >> sh) & 255) * inv / 255) & 255; };
            d = 0xFF000000u | (ch(16) << 16) | (ch(8) << 8) | ch(0);
        }
}

struct Scene {
    ThemeMode mode;
    ARGB accent;
    const char* name;
};

}  // namespace

int main(int argc, char** argv) {
    std::string out = argc > 1 ? argv[1] : ".";
    if (!Startup()) {
        fprintf(stderr, "GDI+ (libgdiplus) did not start\n");
        return 1;
    }
    if (argc > 2) {
        std::string dir = argv[2];
        std::wstring m(dir.begin(), dir.end()), b = m;
        AddFontFile(m + L"/Lexend-Medium.ttf", false);
        AddFontFile(b + L"/Lexend-Bold.ttf", true);
    }
    fprintf(stderr, "Lexend: %s\n", HaveLexend() ? "yes" : "no (fallback font)");
    auto devs = SampleDevices();

    const Scene scenes[] = {
        { ThemeMode::Dark, kJuiceGreen, "dark" },
        { ThemeMode::Oled, kJuiceGreen, "oled" },
        { ThemeMode::Light, kJuiceGreen, "light" },
        { ThemeMode::Dark, Argb(255, 0xB0, 0x7C, 0xFF), "dark-ube" },
        { ThemeMode::Light, Argb(255, 0xFF, 0x8A, 0x3D), "light-tangerine" },
    };
    int files = 0;
    for (const Scene& sc : scenes) {
        Look L = MakeLook(sc.mode, sc.accent);
        uint32_t matte = sc.mode == ThemeMode::Light ? 0xFFDAD8E2u : 0xFF2A2A30u;   // a desktop behind the widget
        for (int names = 0; names < 2; names++)
            for (float scale : { 1.0f, 1.5f }) {
                WidgetModel wm;
                for (auto& d : devs) wm.rows.push_back(d);
                wm.showNames = names != 0;
                wm.anyKnown = true;
                int w, h;
                WidgetSize(wm, scale, w, h);
                Image img(w + 24, h + 24);
                Image wi(w, h);
                PaintWidget(wi, wm, L, scale);
                {
                    Paint g(img);
                    g.Clear(matte);
                    g.Copy(wi, 12, 12);
                }
                char fn[256];
                snprintf(fn, sizeof fn, "%s/widget-%s%s-%d.png", out.c_str(), sc.name, names ? "-names" : "", (int)(scale * 100));
                files += SavePng(img, fn);
            }
        // Settings window at three widths and two scales, plus scrolled
        struct P {
            int w, h;
            float scale;
            float scroll;
            const char* tag;
            bool editing;
        } ps[] = { { 600, 900, 1.0f, 0, "", false }, { 600, 900, 1.0f, 700, "-scrolled", false }, { 420, 760, 1.0f, 0, "-narrow", true },
                   { 900, 1300, 1.5f, 0, "-150", false } };
        for (auto& p : ps) {
            if (sc.mode != ThemeMode::Dark && p.tag[0]) continue;
            if (sc.accent != kJuiceGreen && p.tag[0]) continue;
            PanelModel pm;
            pm.devices = devs;
            pm.devices[3].hidden = true;
            pm.devices[0].renamed = true;
            pm.devices[0].original = L"AirPods Pro";
            pm.theme = sc.mode;
            pm.accent = sc.accent;
            pm.version = L"1.5.0";
            if (p.editing) pm.editing = devs[1].key;
            Image img(p.w, p.h);
            std::vector<Hit> hits;
            PanelVisual v;
            v.scrollY = p.scroll * p.scale;
            if (p.editing) {
                v.keyboard = true;
                v.focused = L"theme:0";
                v.hover[L"refresh"] = 1;
            }
            float ch = 0;
            PaintPanel(img, pm, L, p.scale, hits, v, ch);
            char fn[256];
            snprintf(fn, sizeof fn, "%s/settings-%s%s.png", out.c_str(), sc.name, p.tag);
            files += SavePng(img, fn);
        }
    }
    // the custom colour picker in each theme, a custom accent, and the page at 80% and 125% zoom
    {
        struct Q {
            ThemeMode mode;
            ARGB accent;
            bool pick;
            float scale;
            const char* name;
        } qs[] = { { ThemeMode::Dark, Argb(255, 0x2E, 0xC4, 0xB6), true, 1.0f, "picker-dark" },
                   { ThemeMode::Light, Argb(255, 0xFF, 0x8A, 0x3D), true, 1.0f, "picker-light" },
                   { ThemeMode::Oled, Argb(255, 0xB0, 0x7C, 0xFF), true, 1.0f, "picker-oled" },
                   { ThemeMode::Dark, Argb(255, 0x2E, 0xC4, 0xB6), false, 1.0f, "settings-dark-custom-accent" },
                   { ThemeMode::Dark, kJuiceGreen, false, 0.8f, "settings-dark-z80" },
                   { ThemeMode::Dark, kJuiceGreen, false, 1.25f, "settings-dark-z125" } };
        for (auto& q : qs) {
            Look L = MakeLook(q.mode, q.accent);
            PanelModel pm;
            pm.devices = devs;
            pm.theme = q.mode;
            pm.accent = q.accent;
            pm.version = L"1.5.0";
            if (q.pick) {
                pm.pick.open = true;
                RgbToHsv(q.accent, pm.pick.hue, pm.pick.sat, pm.pick.val);
            }
            Image img(600, 900);
            std::vector<Hit> hits;
            PanelVisual v;
            v.scrollY = q.pick ? 0 : (q.scale < 1 ? 400 : 560) * q.scale;
            if (q.pick) v.hover[L"pick:ok"] = 1;
            float ch = 0;
            PaintPanel(img, pm, L, q.scale, hits, v, ch);
            char fn[256];
            snprintf(fn, sizeof fn, "%s/%s.png", out.c_str(), q.name);
            files += SavePng(img, fn);
        }
    }
    // tray icons: every kind at 16, 20, 24, 32 px, ring and number, on a dark and a light taskbar
    {
        const int sizes[] = { 16, 20, 24, 32 };
        const Kind kinds[] = { Kind::Earbuds, Kind::Headphones, Kind::Headset, Kind::Mouse, Kind::Keyboard, Kind::Gamepad };
        int cell = 40, zoom = 4;
        for (int light = 0; light < 2; light++) {
            Look L = MakeLook(light ? ThemeMode::Light : ThemeMode::Dark, kJuiceGreen);
            Image sheet(cell * 7 * zoom, cell * 4 * zoom);
            {
                Paint g(sheet);
                g.Clear(light ? 0xFFEEEEEEu : 0xFF1C1C1Cu);
            }
            ARGB fg = light ? Argb(255, 0x1A, 0x1A, 0x1A) : Argb(255, 255, 255, 255);
            for (int si = 0; si < 4; si++)
                for (int k = 0; k < 7; k++) {
                    int s = sizes[si];
                    Image ic(s, s);
                    int pcts[] = { 64, 100, 85, 18, 42, 77, 7 };
                    ARGB fill = k == 3 ? L.low : k == 4 ? L.warn : k == 1 ? L.charge : fg;
                    if (k < 6) DrawRingIcon(ic, kinds[k], pcts[k], fg, fill);
                    else DrawNumberIcon(ic, L"7", L.low);
                    // nearest-neighbour enlarge so single pixels can be judged
                    for (int y = 0; y < s * zoom; y++)
                        for (int x = 0; x < s * zoom; x++) {
                            uint32_t p = ic.At(x / zoom, y / zoom);
                            uint32_t& d = sheet.At(k * cell * zoom + 8 * zoom + x, si * cell * zoom + 4 * zoom + y);
                            int a = p >> 24, inv = 255 - a;
                            auto ch = [&](int sh) { return (((p >> sh) & 255) + ((d >> sh) & 255) * inv / 255) & 255; };
                            d = 0xFF000000u | (ch(16) << 16) | (ch(8) << 8) | ch(0);
                        }
                }
            char fn[256];
            snprintf(fn, sizeof fn, "%s/tray-icons-%s.png", out.c_str(), light ? "light" : "dark");
            files += SavePng(sheet, fn);
        }
    }
    // the right-click menu in each theme: the root menu, Devices open, one device's actions open
    {
        struct M {
            ThemeMode mode;
            ARGB accent;
            float scale;
            const char* name;
        } ms[] = { { ThemeMode::Dark, kJuiceGreen, 1.0f, "menu-dark" },
                   { ThemeMode::Oled, kJuiceGreen, 1.0f, "menu-oled" },
                   { ThemeMode::Light, kJuiceGreen, 1.0f, "menu-light" },
                   { ThemeMode::Dark, Argb(255, 0xB0, 0x7C, 0xFF), 1.5f, "menu-dark-ube-150" },
                   { ThemeMode::Light, Argb(255, 0xFF, 0x8A, 0x3D), 1.5f, "menu-light-tangerine-150" } };
        for (auto& mc : ms) {
            Look L = MakeLook(mc.mode, mc.accent);
            float s = mc.scale;
            auto root = SampleMenu();
            auto& devices = root[4].sub;
            auto& acts = devices[0].sub;
            MenuLayout l0 = LayoutMenu(root, s), l1 = LayoutMenu(devices, s), l2 = LayoutMenu(acts, s);
            // placed the way menu.cpp places them: a submenu beside its parent, its first row level with the parent's row
            int x0 = (int)(20 * s), y0 = (int)(20 * s);
            int x1 = x0 + (int)(l0.card.R() + 2 * s - l1.card.x);
            int y1 = y0 + (int)(l0.rows[4].y - l1.rows[0].y);
            int x2 = x1 + (int)(l1.card.R() + 2 * s - l2.card.x);
            int y2 = y1 + (int)(l1.rows[0].y - l2.rows[0].y);
            Image sheet(x2 + l2.w + (int)(20 * s), std::max(y0 + l0.h, y2 + l2.h) + (int)(20 * s));
            {
                Paint g(sheet);
                g.Clear(mc.mode == ThemeMode::Light ? 0xFFDAD8E2u : 0xFF2A2A30u);   // a desktop behind the menu
            }
            Image m0(l0.w, l0.h), m1(l1.w, l1.h), m2(l2.w, l2.h);
            PaintMenu(m0, l0, root, L, s, 4, 4);
            PaintMenu(m1, l1, devices, L, s, 0, 0);
            PaintMenu(m2, l2, acts, L, s, 1, -1);
            Blit(sheet, m0, x0, y0);
            Blit(sheet, m1, x1, y1);
            Blit(sheet, m2, x2, y2);
            char fn[256];
            snprintf(fn, sizeof fn, "%s/%s.png", out.c_str(), mc.name);
            files += SavePng(sheet, fn);
        }
    }
    Shutdown();
    fprintf(stderr, "%d pictures written to %s\n", files, out.c_str());
    return files > 0 ? 0 : 1;
}
