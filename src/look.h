// look: the family's premium look (Refill 2.0's palettes, accent glow, glass cards) for Juice, plus the
// small controls the widget and the Settings window share. Portable: no windows.h, so tests/ can render it.
#pragma once

#include "gfx.h"

#include <string>
#include <vector>

enum class Kind { Headphones, Earbuds, Headset, Mouse, Gamepad, Keyboard, Other };
enum class Sym { BudLeft, BudRight, Case, Bolt, Moon };  // small status symbols

// ---- theme, accent, zoom (settings.ini values) ----
enum class ThemeMode { Dark, Oled, Light };
ThemeMode ParseTheme(const wchar_t* s);   // "dark" / "oled" / "light", anything else = Dark
const wchar_t* ThemeName(ThemeMode m);

constexpr gfx::ARGB kJuiceGreen = gfx::Argb(255, 0x5F, 0xD0, 0x68);
struct AccentPreset {
    const wchar_t* name;
    gfx::ARGB color;
};
const std::vector<AccentPreset>& AccentPresets();   // the family's presets, Juice green first
bool ParseAccent(const std::wstring& s, gfx::ARGB& out);   // "#RRGGBB" or "RRGGBB"; false = keep the default
std::wstring AccentHex(gfx::ARGB c);                      // "#5FD068"

// Hue 0..360, saturation and value 0..1 (the custom colour picker).
gfx::ARGB HsvToRgb(float h, float s, float v);
void RgbToHsv(gfx::ARGB c, float& h, float& s, float& v);
int PresetIndex(gfx::ARGB c);   // which preset this accent is, or -1 for a custom colour

const std::vector<int>& ZoomSteps();   // 80, 90, 100, 110, 125, 150
int ParseZoom(const std::wstring& s);  // a saved zoom, snapped to the nearest step; junk = 100

// ---- palette ----
struct Look {
    ThemeMode mode = ThemeMode::Dark;
    bool light = false;
    gfx::ARGB canvasTop, canvasBottom;
    int glowA, glowB, grain;
    gfx::ARGB edgeTop, edgeBottom;           // the lit edge of a glass card
    gfx::ARGB card, cardSoft, cardHi, cardHover;
    gfx::ARGB btn, btnHover;
    gfx::ARGB field, border, hairline;
    gfx::ARGB text, sub, dim, track;
    gfx::ARGB red;
    gfx::ARGB menuBack, menuHi, menuSep, menuEdge;
    gfx::ARGB accent, partner, accentText, ink;   // ink = text on an accent fill
    gfx::ARGB low, warn, charge, stale;           // battery tones
};
Look MakeLook(ThemeMode mode, gfx::ARGB accent);
gfx::ARGB Partner(gfx::ARGB accent);   // the second glow colour: the accent's hue turned 310 degrees
float Contrast(gfx::ARGB a, gfx::ARGB b);   // WCAG contrast ratio of two opaque colours

// ---- painting ----
// The page picture: a vertical gradient, the accent glow top-right, the partner glow bottom-left and a fine
// grain. Built in software (exact on both systems) and cached per size.
void PaintCanvas(gfx::Image& img, const Look& L);
gfx::Image& CachedCanvas(int w, int h, const Look& L);   // the same, kept for the last few sizes
// A glass card: soft see-through fill and a lit edge (bright on top, fading down).
void PaintGlass(gfx::Paint& g, const gfx::RectF& r, float radius, const Look& L, float hover = 0, bool hi = false);
// A soft accent light under something bright (dark themes only).
void PaintHalo(gfx::Paint& g, const gfx::RectF& r, float radius, gfx::ARGB c, float spread, int alpha);
// The juicy level bar: track, then an accent-to-partner gradient with a gloss line. fraction 0..1.
void PaintBar(gfx::Paint& g, const gfx::RectF& r, float fraction, gfx::ARGB a, gfx::ARGB b, const Look& L, bool glossy);
// A switch: on = accent gradient pill and white knob. t = 0 (off) .. 1 (on), animated by the caller.
void PaintToggle(gfx::Paint& g, const gfx::RectF& r, float t, float hover, const Look& L);
// The keyboard ring around a focused control (only drawn in keyboard mode).
void PaintRing(gfx::Paint& g, const gfx::RectF& r, float radius, const Look& L, float scale);
