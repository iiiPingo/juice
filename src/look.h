// look: Juice's theme, accent and zoom values and the DrinkUIKit palette they give. Portable (no windows.h).
// Colours and motion come from drinkkit.h, a copy of DrinkUIKit's native header (native\check.cmd proves it
// still matches the kit). Only Dark and OLED exist: Light was removed in 1.7.0.
#pragma once

#include "drinkkit.h"
#include "gfx.h"

#include <memory>
#include <string>
#include <vector>

enum class Kind { Headphones, Earbuds, Headset, Mouse, Gamepad, Keyboard, Other };
enum class Sym { BudLeft, BudRight, Case, Bolt, Moon };  // small status symbols

// ---- theme, accent, zoom (settings.ini values) ----
enum class ThemeMode { Dark, Oled };
// "oled" and anything missing or unreadable = OLED (the default). "dark" = Dark. "light" (Minibar's Apply to
// all can still send it) = Dark, the nearest of the two.
ThemeMode ParseTheme(const wchar_t* s);
const wchar_t* ThemeName(ThemeMode m);
drinkkit::Theme KitTheme(ThemeMode m);

constexpr gfx::ARGB kDefaultAccent = gfx::Argb(255, 0xF2, 0xC1, 0x4E);   // the kit's locked accent
bool ParseAccent(const std::wstring& s, gfx::ARGB& out);   // "#RRGGBB" or "RRGGBB"; false = keep the default
std::wstring AccentHex(gfx::ARGB c);                      // "#F2C14E"
const std::vector<gfx::ARGB>& AccentSwatches();           // the kit's eleven, in its order
int SwatchIndex(gfx::ARGB c);                             // which swatch this accent is, or -1 for a custom colour

// Hue 0..360, saturation and value 0..1 (the colour picker).
gfx::ARGB HsvToRgb(float h, float s, float v);
void RgbToHsv(gfx::ARGB c, float& h, float& s, float& v);

const std::vector<int>& ZoomSteps();   // 80, 90 ... 200 (the kit's .1 steps)
int ParseZoom(const std::wstring& s);  // a saved zoom, snapped to the nearest step; junk = 100
int ZoomStep(int zoom, int dir);       // the next step up (+1) or down (-1), kept inside the range

// ---- palette: the kit's colours for one theme, plus Juice's battery tones ----
struct Look {
    ThemeMode mode = ThemeMode::Oled;
    gfx::ARGB bg, nav, card, inner, hover, border, text, sub, dim, track, red, green, raised, edge;   // drinkkit::Palette
    gfx::ARGB accent, accentText, ink;   // accentText: the accent lifted on dark so it never vanishes; ink: text on an accent fill
    gfx::ARGB low, warn, charge, stale;  // battery tones
    float glow = 0.25f;                  // corner light strength
};
Look MakeLook(ThemeMode mode, gfx::ARGB accent);
float Contrast(gfx::ARGB a, gfx::ARGB b);   // WCAG contrast ratio of two opaque colours

// The kit's corner light: a radial light in the top right corner, painted solid (no alpha) so a frame only copies it.
// Dithered with a 4x4 Bayer matrix so it never bands. The shape is worked out once per size; a new colour or
// strength only looks every pixel up again (CornerLight in DrinkUIKit's Kit.cs).
class CornerLight {
public:
    // w x h pixels, light centred at (cx, cy) inside them with this radius; bg and tint are opaque colours.
    void Build(int w, int h, float cx, float cy, float radius, gfx::ARGB bg, gfx::ARGB tint, float strength);
    gfx::Image* Image() { return img_.get(); }

private:
    std::unique_ptr<gfx::Image> img_;
    std::vector<uint16_t> shape_;
    std::vector<uint32_t> lut_ = std::vector<uint32_t>(1024 * 16);
    std::wstring shapeKey_, paintKey_;
};
