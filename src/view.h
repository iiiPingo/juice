// view: what the widget and the right-click menu look like, laid out and painted from plain data, in DrinkUIKit's
// style (ui.h). Portable (no windows.h): main.cpp, widget.cpp and menu.cpp fill the models; tests/ render the same code.
#pragma once

#include "glyphs.h"
#include "ui.h"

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

// A device symbol or status symbol copied 1:1 at whole pixels (kept pictures, so no frame draws them again).
void DrawKeptGlyph(gfx::Paint& g, Kind k, gfx::ARGB c, float x, float y, float side);
void DrawKeptSymbol(gfx::Paint& g, Sym sym, gfx::ARGB c, float x, float y, float side);

// ---- widget ----
enum class WidgetStyle { Pill, Compact, Full };
WidgetStyle ParseWidgetStyle(int v);   // 0 pill, 1 compact, 2 full; anything else = pill

struct WidgetModel {
    std::vector<DevRow> rows;   // shown devices, in order
    bool showNames = false;     // names beside the level (compact and full)
    bool anyKnown = false;      // false: "Looking for your devices..."
    WidgetStyle style = WidgetStyle::Pill;
};
// What the mouse is doing to the widget (0..1 each): the border warms and a halo shows on hover, a press compresses it.
struct WidgetFx {
    float hover = 0, press = 0;
};
// Size of the picture in pixels at this scale (dpi / 96 x zoom / 100). It has a see-through margin round the body
// for the halo and the soft shadow.
void WidgetSize(const WidgetModel& m, float scale, int& w, int& h);
gfx::RectF WidgetBody(const WidgetModel& m, float scale);   // the pill / card itself inside the picture
// The room the Full look keeps for a row's percentage: never less than "100%" needs.
float FullPctWidth(const ui::Ui& u);
// Paints the whole widget into img (sized by WidgetSize). Outside the body stays see-through.
void PaintWidget(gfx::Image& img, const WidgetModel& m, const Look& L, float scale, const WidgetFx& fx, bool effects = true);
// A small picture of one widget style for the Settings page (device level shown as "78%").
void PaintWidgetPreview(const ui::Ui& u, const gfx::RectF& box, WidgetStyle style, bool selected);

// ---- Settings window model (settings.cpp draws it; main.cpp fills it) ----
struct PanelModel {
    std::vector<DevRow> devices;   // every known device, hidden ones too, in the saved widget order
    bool widget = true, onTop = false, names = false, smooth = true, reduced = false, autostart = true;
    ThemeMode theme = ThemeMode::Oled;
    gfx::ARGB accent = kDefaultAccent;
    int zoom = 100, iconStyle = 0, alertAt = 20;
    WidgetStyle widgetStyle = WidgetStyle::Pill;
    std::wstring version;
};

// The label an alert choice shows.
std::wstring AlertLabel(int v);

// ---- right-click menu (tray icon and widget) ----
// Juice's own menu in the kit's style: the lifted floating panel, hairlines, one highlight and an accent check mark.
// main.cpp fills the items; menu.cpp runs the windows.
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

// ---- keymode (focus outlines only after the keyboard was used) ----
// Windows hands focus around on its own (activation, popups closing); an outline then looks like a stray one.
// It shows only after Tab or an arrow key (without Alt or Win) and hides on any mouse press.
struct KeyMode {
    bool on = false;
    void Key(int vk, bool alt, bool win) {
        if (alt || win) return;
        if (vk == 0x09 /* Tab */ || (vk >= 0x25 && vk <= 0x28) /* arrows */) on = true;
    }
    void Mouse() { on = false; }
};
