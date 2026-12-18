// drinkkit.h: DrinkUIKit's locked look and motion for the native (C++) drink apps, Juice first.
// Header only, no windows.h, C++17. Colours are 0xAARRGGBB, the same layout as Juice's gfx::ARGB.
// Mirrors src/Kit.cs and DESIGN.md; when the kit changes there, change it here too (native/drinkkit_test.cpp checks both agree).
#pragma once

#include <cmath>
#include <cstdint>
#include <string>
#include <unordered_map>

namespace drinkkit {

using ARGB = uint32_t;
constexpr ARGB Rgb(uint32_t v) { return 0xFF000000u | (v & 0xFFFFFFu); }
constexpr int A(ARGB c) { return (c >> 24) & 255; }
constexpr int R(ARGB c) { return (c >> 16) & 255; }
constexpr int G(ARGB c) { return (c >> 8) & 255; }
constexpr int B(ARGB c) { return c & 255; }
constexpr ARGB Argb(int a, int r, int g, int b) { return (ARGB)(a & 255) << 24 | (ARGB)(r & 255) << 16 | (ARGB)(g & 255) << 8 | (ARGB)(b & 255); }

inline float Clamp01(float t) { return t < 0 ? 0 : t > 1 ? 1 : t; }

// straight blend of every channel, t 0..1 (as Draw.Mix)
inline ARGB Mix(ARGB a, ARGB b, float t) {
    t = Clamp01(t);
    auto ch = [t](int x, int y) { return (int)(x + (y - x) * t); };
    return Argb(ch(A(a), A(b)), ch(R(a), R(b)), ch(G(a), G(b)), ch(B(a), B(b)));
}
inline ARGB Alpha(ARGB c, float a) { return (c & 0xFFFFFFu) | (ARGB)(int)(255 * Clamp01(a)) << 24; }

// ---- the pick (Anas, 2026-12-17): AniTrack, OLED, Snappy, #F2C14E, Capsule, Card, 3 layers, Flat ----
enum class Theme { Dark, Oled, Light };
constexpr uint32_t DefaultAccent = 0xF2C14E;
constexpr uint32_t Swatches[] = { 0xF2C14E, 0xD99A62, 0x4CA8FF, 0x3DDBB0, 0x5FD068, 0xFF8A3D, 0xD0644A, 0xF25F5C, 0xFF5C9E, 0xB07CFF, 0xC8C8C8 };
constexpr float CardRadius = 16;                                         // AniTrack cards
inline float ButtonRadius(float height) { return height / 2; }           // Capsule

struct Palette { ARGB bg, nav, card, inner, hover, border, text, sub, dim, track, red, green, raised, edge; };

inline Palette For(Theme t) {
    if (t == Theme::Light)
        return { Rgb(0xB5A68F), Rgb(0xAA9A82), Rgb(0xC3B5A0), Rgb(0xCDC0AC), Rgb(0xB8A993), Rgb(0x9B8B72), Rgb(0x170F08), Rgb(0x31261A),
                 Rgb(0x47392A), Rgb(0x877660), Rgb(0x7C180A), Rgb(0x1D480F), Rgb(0xC9BCA8), Rgb(0x928168) };
    bool o = t == Theme::Oled;
    return { Rgb(o ? 0x000000 : 0x1C1C1E), Rgb(o ? 0x000000 : 0x18181A), Rgb(o ? 0x0C0C0E : 0x252528), Rgb(o ? 0x151518 : 0x2F2F33),
             Rgb(o ? 0x202025 : 0x3A3A3F), Rgb(o ? 0x222227 : 0x3B3B40), Rgb(0xF2F2F2), Rgb(0xB2B2B6), Rgb(0x86868D),
             Rgb(o ? 0x2C2C33 : 0x505056), Rgb(0xF06060), Rgb(0x5FD068), Rgb(o ? 0x17171B : 0x2A2A2E), Rgb(o ? 0x2C2C33 : 0x47474D) };
}

// text on an accent fill
inline ARGB Ink(ARGB c) { return R(c) * .299f + G(c) * .587f + B(c) * .114f > 130 ? Rgb(0x161616) : Rgb(0xFFFFFF); }

// the accent as a line or letter: darkened on Light, lifted when a deep accent would vanish on a dark canvas
inline ARGB AccentText(ARGB accent, Theme t) {
    if (t == Theme::Light) return Mix(accent, Rgb(0), .45f);
    float light = R(accent) * .299f + G(accent) * .587f + B(accent) * .114f;
    return light >= 120 ? accent : Mix(accent, Rgb(0xFFFFFF), (120 - light) / (255 - light));
}

// corner light strength by theme (top right, 80% of the long side)
inline float GlowStrength(Theme t) { return t == Theme::Oled ? .25f : .17f; }

// ---- motion ----
enum class Motion { Snappy, Smooth, Springy, Off };
namespace ms {
constexpr float HoverIn = 140, HoverOut = 240, Slide = 260, Popup = 180, Menu = 170, Toast = 220, Fade = 200, Click = 460, Tip = 120, TipDelay = 500;
constexpr int DriftIdle = 20000;   // the corner light glides to a stop after this long without input
}

inline float Bezier(float x, float x1, float y1, float x2, float y2) {
    float lo = 0, hi = 1, t = x;
    for (int i = 0; i < 18; i++) {
        t = (lo + hi) / 2;
        float u = 1 - t, bx = 3 * u * u * t * x1 + 3 * u * t * t * x2 + t * t * t;
        if (bx < x) lo = t; else hi = t;
    }
    float v = 1 - t;
    return 3 * v * v * t * y1 + 3 * v * t * t * y2 + t * t * t;
}

// Snappy, Smooth (AniTrack's curve) and Springy (a small overshoot). Colour fades always use Smooth: they never overshoot.
inline float Ease(Motion m, float x) {
    if (x >= 1) return 1;
    if (x <= 0) return 0;
    if (m == Motion::Snappy) return Bezier(x, .2f, 0, 0, 1);
    if (m == Motion::Springy) return Bezier(x, .34f, 1.45f, .64f, 1);
    return Bezier(x, .22f, 1, .36f, 1);
}

// Tweens and springs that carry on from wherever they are, so every movement can be interrupted.
// Call them while painting with the same clock; afterwards Moving() says whether to ask for another frame.
// When it is false, stop the frame timer: a settled window does no work at all.
class Animator {
public:
    Motion motion = Motion::Snappy;

    void BeginFrame() { moving_ = false; }
    bool Moving() const { return moving_; }
    void Move() { moving_ = true; }

    float To(const std::string& key, float target, float duration, int64_t now, bool colour = false) {
        duration *= Scale();
        auto it = all_.find(key);
        if (it == all_.end()) it = all_.emplace(key, Tween{ target, target, target, 0, now, now }).first;
        Tween& t = it->second;
        if (t.to != target) { t.from = t.value; t.to = target; t.start = now; }
        float p = duration <= 0 ? 1 : (now - t.start) / duration;
        if (p >= 1 || t.from == t.to) t.value = t.from = t.to;
        else { t.value = t.from + (t.to - t.from) * Ease(colour ? Motion::Smooth : motion, p); moving_ = true; }
        return t.value;
    }

    float Spring(const std::string& key, float target, float stiffness, float damping, int64_t now) {
        auto it = all_.find(key);
        if (it == all_.end()) it = all_.emplace(key, Tween{ target, target, target, 0, now, now }).first;
        Tween& t = it->second;
        if (motion == Motion::Off) { t.value = t.to = target; t.speed = 0; return target; }
        bool resting = t.speed == 0 && t.value == t.to;
        float dt = resting ? .008f : (float)(now - t.last < 48 ? now - t.last : 48) / 1000;
        t.last = now; t.to = target;
        if (resting && t.value == target) return target;
        if (motion == Motion::Snappy) { stiffness *= 2.2f; damping *= 1.8f; }
        if (motion == Motion::Springy) damping *= .65f;
        for (float left = dt; left > 0; left -= .004f) {
            float step = left < .004f ? left : .004f;
            t.speed += ((target - t.value) * stiffness - t.speed * damping) * step;
            t.value += t.speed * step;
        }
        if (std::fabs(t.value - target) < .003f && std::fabs(t.speed) < .05f) { t.value = target; t.speed = 0; }
        else moving_ = true;
        return t.value;
    }

    // start a key at one value so the next To() slides from there
    void Set(const std::string& key, float value, int64_t now) { all_[key] = Tween{ value, value, value, 0, now, now }; }

private:
    struct Tween { float from, to, value, speed; int64_t start, last; };
    std::unordered_map<std::string, Tween> all_;
    bool moving_ = false;
    float Scale() const { return motion == Motion::Snappy ? .65f : motion == Motion::Off ? 0.f : 1.f; }
};

// hover fades in quickly and leaves slowly
inline float Hover(Animator& a, const std::string& id, bool on, int64_t now) { return a.To(id + ".h", on ? 1.f : 0.f, on ? ms::HoverIn : ms::HoverOut, now, true); }

}  // namespace drinkkit
