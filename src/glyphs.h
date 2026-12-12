// glyphs: Juice's device symbols (mouse, keyboard, controller, headphones, headset, earbuds) and status
// symbols, drawn at the exact pixel size asked for, so they stay sharp at every scale and zoom.
// Portable: the tray icons (icons.cpp), the widget and the Settings window all draw from here.
#pragma once

#include "look.h"

// All of these paint over what `out` already holds (premultiplied "over"), inside the given box.
void DrawGlyph(gfx::Image& out, Kind kind, gfx::ARGB color, float x, float y, float side);
void DrawSymbol(gfx::Image& out, Sym sym, gfx::ARGB color, float x, float y, float side);

// Tray pictures (out is square): the device symbol inside a ring that fills with the level (-1 = unknown,
// track only), or just a number.
void DrawRingIcon(gfx::Image& out, Kind kind, int pct, gfx::ARGB fg, gfx::ARGB fill);
void DrawNumberIcon(gfx::Image& out, const std::wstring& text, gfx::ARGB color);

// Juice's logo: a squircle in the accent gradient with a white ring and bolt (the exe icon's design).
void DrawLogo(gfx::Paint& g, const gfx::RectF& r, const Look& L);
