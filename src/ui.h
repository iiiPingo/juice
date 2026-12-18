// ui: DrinkUIKit's controls drawn with Juice's renderer, number for number from the kit's Controls.cs / Surface.cs
// (card = "3 layers", capsule flat buttons, toggle with a dark knob, segmented pills with a gliding highlight,
// swatches, halo, click bloom). Portable (no windows.h): the Settings window, the widget and the tests share it.
// All rectangles are in device pixels; `s` (dpi x zoom) turns the kit's logical sizes into pixels.
#pragma once

#include "look.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace ui {

using gfx::ARGB;
using gfx::Paint;
using gfx::RectF;

gfx::Font& Fnt(bool bold, float devicePx);   // one Font per size, kept (making fonts is the slowest part of a frame)

// What a control looks like right now. Hover, press and pulse come from the window's Animator.
struct Fx {
    float hover = 0;    // 0..1
    float press = 0;    // 0..1, spring
    float pulse = -1;   // click bloom progress 0..1, -1 = none
};

struct Ui {
    Paint& g;
    const Look& L;
    float s;           // device pixels per kit pixel
    bool fx = true;    // false = Reduced effects: no halos, no bloom, no glow

    float S(float v) const { return v * s; }
    gfx::Font& T(bool bold, float kitPx) const { return Fnt(bold, kitPx * 1.1f * s); }   // the kit sets text 10% up
    void Text(const std::wstring& t, const RectF& r, ARGB c, float kitPx = 13, bool bold = false, gfx::Align a = gfx::Align::Left) const;
    float Width(const std::wstring& t, float kitPx = 13, bool bold = false) const;      // device pixels

    // Draw.Halo: a soft light around a shape (accent hover, popup shadows)
    void Halo(const RectF& r, float rad, ARGB c, float strength) const;
    // Surface.Card with Depth 0 ("3 layers"): flat fill, thin border, accent warms in on hover. Radius 16.
    void Card(const RectF& r, float hover = 0) const;
    // 44 x 24 switch. on = colour 0..1, knob = knob position 0..1 (springs), press 0..1.
    void Toggle(float x, float y, float on, float knob, const Fx& f) const;
    // kind: 0 normal, 1 accent, 2 ghost, 3 danger. grow = the little swell on a repeat click.
    void Button(const RectF& r, const std::wstring& label, int kind, const Fx& f) const;
    // A button that is only a drawn symbol: a plus, a minus, a chevron (dir 0 up 1 down), or a pencil.
    enum class Icon { Plus, Minus, Up, Down, Pencil };
    void IconButton(const RectF& r, Icon icon, const Fx& f, bool enabled = true) const;
    void DrawIcon(const RectF& r, Icon icon, ARGB c) const;
    // Segmented pills; widths from SegWidths. pillX/pillW = the animated highlight (device px, absolute).
    float SegmentsTotal(const std::vector<float>& w) const;
    std::vector<float> SegWidths(const std::vector<std::wstring>& items, float maxW, float pad = 26) const;
    void Segments(float x, float y, const std::vector<std::wstring>& items, const std::vector<float>& w, int selected, float pillX, float pillW,
                  const std::vector<Fx>& itemFx) const;
    // One colour disc: grows with a halo on hover, a crisp ring when picked. plus = the "custom colour" disc.
    void Swatch(float cx, float cy, float radius, ARGB color, const Fx& f, float ring, bool plus) const;
    // The text field box (halo and accent edge when focused).
    void Field(const RectF& r, float focus, float hover) const;
    // Soft bloom of the accent after a click.
    void Ripple(const RectF& r, float rad, float pulse) const;
    // A light line under the top of a row, between rows
    void Hairline(float x0, float x1, float y, ARGB c) const;
    // Juice's mark (ring and bolt) in one colour: the colourless logo at the top of the side list
    void Mark(const RectF& r, ARGB c) const;
    // The drag handle (six dots)
    void Handle(const RectF& r, ARGB c) const;
    // keyboard focus: the accent edge and a faint halo, like a focused text field
    void FocusRing(const RectF& r, float rad) const;
};

// a colour with its own alpha scaled by a (0..1)
inline ARGB AlphaMul(ARGB c, float a) { return gfx::WithAlpha(c, (int)std::lround(255 * std::max(0.f, std::min(1.f, a)) * (gfx::A(c) / 255.f))); }
// The kit's click bump
inline float Bump(float pulse) { return pulse < 0 ? 0.f : std::sin(3.14159265f * std::min(1.f, pulse * 1.6f)); }

}  // namespace ui
