// view: what the widget and the Settings window look like, laid out and painted from plain data.
// Portable (no windows.h): main.cpp and panel.cpp fill the models; tests/ render the same code on Linux.
#pragma once

#include "glyphs.h"

#include <map>
#include <string>
#include <vector>

enum class Tone { Normal, Warn, Low, Charging, Stale };
gfx::ARGB ToneColor(const Look& L, Tone t);

struct DevRow {
    std::wstring key, name, original, via;
    Kind kind = Kind::Other;
    int percent = -1;
    float shown = -1;   // the level drawn while it eases toward percent (-1 = percent)
    bool charging = false, stale = false;
    bool buds = false;
    int left = -1, right = -1, box = -1;
    bool leftChg = false, rightChg = false, boxChg = false;
    bool hidden = false, present = true, renamed = false;
    Tone tone = Tone::Normal;
    std::wstring seen;  // "last seen 5 min ago" for a quiet device (Settings only)
};

// ---- widget ----
struct WidgetModel {
    std::vector<DevRow> rows;   // shown devices, in order
    bool showNames = false;
    bool anyKnown = false;      // false: "Looking for your devices..."
};
// Size in pixels at this scale (dpi / 96 x zoom / 100).
void WidgetSize(const WidgetModel& m, float scale, int& w, int& h);
// Paints the whole widget into img (sized by WidgetSize): rounded window, page picture, device tiles.
// Outside the rounded corners stays see-through.
void PaintWidget(gfx::Image& img, const WidgetModel& m, const Look& L, float scale);

// ---- Settings window ----
// The custom accent picker (the "+" circle): a sheet over the page with a saturation / brightness square,
// a hue strip, a #RRGGBB field and the presets, like Fizz's colour dialog.
struct ColourPick {
    bool open = false;
    float hue = 0, sat = 1, val = 1;
};

struct PanelModel {
    std::vector<DevRow> devices;   // every known device, hidden ones too
    bool widget = true, onTop = false, names = false, smooth = true, autostart = true;
    ThemeMode theme = ThemeMode::Dark;
    gfx::ARGB accent = kJuiceGreen;
    int zoom = 100, iconStyle = 0, alertAt = 20;
    std::wstring version;
    std::wstring editing;          // key of the device being renamed ("" = none)
    ColourPick pick;
};

// Something the mouse or keyboard can act on. tag names it ("widget", "theme:1", "rename:<key>", ...).
struct Hit {
    std::wstring tag;
    gfx::RectF r;       // in content coordinates (before scrolling)
    float radius = 8;
    bool focusable = true;
};

// What moves: hover and switch positions per tag (0..1), set by the window; missing = 0 / the real state.
struct PanelVisual {
    std::map<std::wstring, float> hover, toggle;
    std::wstring pressed, focused;
    bool keyboard = false;      // show the focus ring (only after Tab or an arrow key)
    float scrollY = 0;
    gfx::RectF editBox;         // out: where the rename field sits (content coordinates)
    gfx::RectF hexBox, pickSV, pickHue;   // out: the picker's #RRGGBB field, square and hue strip (content coordinates)
    // Scrolling: with fast set (only the scroll position is moving), the page is drawn once into a kept
    // see-through picture and each frame just lays it over the background at the new offset.
    bool fast = false;
    unsigned modelGen = 0;      // changes whenever the model does, so the kept page picture is redrawn
    bool usedCache = false;     // out: this frame came from the kept picture
    std::wstring stats;         // debug frame timings, drawn in a corner when not empty
};

// Tags: "accent:<n>" with n = the number of presets is the "+" circle (custom colour). The picker's own
// controls are "pick:sv", "pick:hue", "pick:hex", "pick:sw:<i>", "pick:ok", "pick:cancel"; "pick:back" covers
// the dimmed page and "pick:sheet" the sheet (neither does anything, they only stop clicks reaching the page).
std::wstring CustomAccentTag();

// Lays out (and, with g, paints) the Settings page for a window `width` pixels wide at this scale.
// Returns the content height in pixels. hits gets every clickable thing.
float PanelPage(const PanelModel& m, const Look& L, float width, float scale, gfx::Paint* g, std::vector<Hit>* hits, PanelVisual& v);
// The whole window: page picture, content scrolled by v.scrollY, and the slim scroll bar when it scrolls.
void PaintPanel(gfx::Image& img, const PanelModel& m, const Look& L, float scale, std::vector<Hit>& hits, PanelVisual& v, float& contentH);
// Draws the kept page picture ahead of time (when idle), so the first frame of the next scroll is fast too.
void WarmPanelCache(int w, int h, const PanelModel& m, const Look& L, float scale, PanelVisual& v);
// Frees the kept page picture (window closed).
void DropPanelCache();
// The scroll bar's thumb for a viewport (empty when everything fits).
gfx::RectF ScrollThumb(float viewW, float viewH, float contentH, float scrollY, float scale);

// The label a theme / zoom / alert / icon style choice shows.
std::wstring AlertLabel(int v);

// ---- right-click menu (tray icon and widget) ----
// Juice's own menu in the premium look, in place of Windows' plain one: the theme's menu colours, an accent
// check mark, rounded rows and a soft shadow. main.cpp fills the items; menu.cpp runs the windows.
struct MenuItem {
    std::wstring text;
    int id = 0;                     // the command it gives back (0 = none)
    bool separator = false, checked = false, enabled = true, bold = false;
    std::vector<MenuItem> sub;      // a submenu that opens to the side
    bool Selectable() const { return !separator && enabled; }
};
struct MenuLayout {
    int w = 0, h = 0;               // the picture, shadow included
    gfx::RectF card;                // the menu itself inside the picture
    std::vector<gfx::RectF> rows;   // one per item, separators too
};
MenuLayout LayoutMenu(const std::vector<MenuItem>& items, float scale);
// The item under (x, y) in picture coordinates, or -1 (outside, a separator's gap or the padding).
int MenuItemAt(const MenuLayout& l, const std::vector<MenuItem>& items, float x, float y);
// hot = the highlighted row, open = the row whose submenu is showing (also highlighted); -1 for none.
void PaintMenu(gfx::Image& img, const MenuLayout& l, const std::vector<MenuItem>& items, const Look& L, float scale, int hot, int open);

// ---- keymode (focus rings only after the keyboard was used) ----
// Windows hands focus around on its own (activation, popups closing); a ring then looks like a stray outline.
// Rings show only after Tab or an arrow key (without Alt or Win) and hide on any mouse press.
struct KeyMode {
    bool on = false;
    void Key(int vk, bool alt, bool win) {
        if (alt || win) return;
        if (vk == 0x09 /* Tab */ || (vk >= 0x25 && vk <= 0x28) /* arrows */) on = true;
    }
    void Mouse() { on = false; }
};
