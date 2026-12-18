// The Settings window ("Open Juice"). Layout and drawing commands come from pages.cpp (panelcore.h explains the
// frame); this file is the window: the paint pipeline that only repaints what changed, frames paced to the screen's
// refresh while something moves (and no thread work, timer or paint while nothing does), scrolling by moving
// pixels, the mouse and keyboard, and the two real text boxes (rename and #RRGGBB).
//
// Outlines for the keyboard show only after Tab or an arrow key and hide on any mouse press (KeyMode), so Windows
// handing focus around never leaves a stray outline.
#include "panelcore.h"

#include <dwmapi.h>
#include <windowsx.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <thread>

namespace panel {

Win st;

namespace {

#ifdef JUICE_DEV
const wchar_t kClass[] = L"JuiceSettingsDev";
#else
const wchar_t kClass[] = L"JuiceSettings";
#endif
enum : UINT { WM_FRAME = WM_APP + 20, WM_ENDEDIT = WM_APP + 21 };
enum : UINT_PTR { TIMER_DRIFT = 1, TIMER_TIP = 2 };

using namespace gfx;

HANDLE g_wake = nullptr;           // set while something moves: the pacer thread asks for one frame per refresh
std::thread g_pacer;
std::atomic<bool> g_quit{ false }, g_pending{ false };
HFONT g_editFont = nullptr;
int g_editFontPx = 0;
HBRUSH g_editBrush = nullptr;
COLORREF g_editBack = 0;
WNDPROC g_editProc = nullptr;
bool g_inFrame = false;
RECT g_tipRect{};
bool g_tipOn = false;
std::wstring g_tipText;
float g_tipX = 0;
RECT g_present{};                  // pixels that moved without being repainted (scrolling): show them too

std::wstring IniFile() { return DataDir() + L"\\settings.ini"; }

float ScaleNow() {
    int d = st.wnd ? (int)GetDpiForWindow(st.wnd) : 96;
    return (d > 0 ? d : 96) / 96.f * AppZoom() / 100.f;
}

RECT ToRect(const RectF& r) { return { (LONG)std::floor(r.x), (LONG)std::floor(r.y), (LONG)std::ceil(r.R()), (LONG)std::ceil(r.B()) }; }
bool Empty(const RECT& r) { return r.right <= r.left || r.bottom <= r.top; }
bool Overlap(const RECT& a, const RECT& b) { return a.left < b.right && b.left < a.right && a.top < b.bottom && b.top < a.bottom; }
RECT Union(const RECT& a, const RECT& b) {
    if (Empty(a)) return b;
    if (Empty(b)) return a;
    return { std::min(a.left, b.left), std::min(a.top, b.top), std::max(a.right, b.right), std::max(a.bottom, b.bottom) };
}
RECT Clip(RECT r) {
    r.left = std::max(0L, r.left);
    r.top = std::max(0L, r.top);
    r.right = std::min((LONG)st.W, r.right);
    r.bottom = std::min((LONG)st.H, r.bottom);
    return r;
}
RectF ToF(const RECT& r) { return { (float)r.left, (float)r.top, (float)(r.right - r.left), (float)(r.bottom - r.top) }; }

RECT BodyPx() { return Clip(ToRect(st.bodyR)); }

// where a command or hit box is in the window: list items move with the scroll and stop at the list's edges
RECT WinRect(const RectF& b, bool body) {
    if (!body) return Clip(ToRect(b));
    RectF r{ b.x, b.y + st.bodyR.y - st.scroll, b.w, b.h };
    RECT x = ToRect(r), lim = BodyPx();
    x.left = std::max(x.left, lim.left);
    x.right = std::min(x.right, lim.right);
    x.top = std::max(x.top, lim.top);
    x.bottom = std::min(x.bottom, lim.bottom);
    return Empty(x) ? RECT{ 0, 0, 0, 0 } : Clip(x);
}

RECT HitWin(const HitRec& h, float grow) {
    RectF r = h.r;
    r.x -= grow;
    r.y -= grow;
    r.w += 2 * grow;
    r.h += 2 * grow;
    return WinRect(r, h.body);
}

const HitRec* HitAt(float x, float y) {
    const HitRec* best = nullptr;
    float cy = y - st.bodyR.y + st.scroll;
    bool inBody = st.bodyR.Has(x, y);
    for (auto it = st.hits.rbegin(); it != st.hits.rend(); ++it) {
        const HitRec& h = *it;
        bool in = h.body ? inBody && h.r.Has(x, cy) : h.r.Has(x, y);
        if (in && (!best || h.layer > best->layer)) best = &h;
    }
    return best;
}

const HitRec* HitById(const std::wstring& id) {
    for (auto& h : st.hits)
        if (h.id == id) return &h;
    return nullptr;
}

int TopLayer() {
    int t = 0;
    for (auto& h : st.hits) t = std::max(t, h.layer);
    return t;
}

float NavTarget() { return st.collapsed || st.W < 640 * st.s ? 56.f : 188.f; }

}  // namespace

int64_t NowMs() {
    static LARGE_INTEGER f{};
    if (!f.QuadPart) QueryPerformanceFrequency(&f);
    LARGE_INTEGER c;
    QueryPerformanceCounter(&c);
    return (int64_t)(c.QuadPart * 1000 / f.QuadPart);
}

std::string Key(const std::wstring& id) {
    if (id.empty()) return "";
    int n = WideCharToMultiByte(CP_UTF8, 0, id.c_str(), (int)id.size(), nullptr, 0, nullptr, nullptr);
    std::string s(n, 0);
    WideCharToMultiByte(CP_UTF8, 0, id.c_str(), (int)id.size(), s.data(), n, nullptr, nullptr);
    return s;
}

bool Reduced() { return AppReduced(); }

ui::Fx FxOf(const std::wstring& id) {
    ui::Fx f;
    std::string k = Key(id);
    bool off = st.anim.motion == drinkkit::Motion::Off;
    f.hover = drinkkit::Hover(st.anim, k, st.hoverId == id, st.now);
    bool tap = st.tapId == id && st.now - st.tapAt < 90 && !off;
    if (tap) st.anim.Move();
    f.press = (st.pressId == id || tap) ? st.anim.Spring(k + ".p", 1, 900, 55, st.now) : st.anim.Spring(k + ".p", 0, 560, 22, st.now);
    auto it = st.pulses.find(id);
    if (it != st.pulses.end()) {
        float p = (st.now - it->second) / 460.f;
        if (p >= 1) st.pulses.erase(it);
        else {
            st.anim.Move();
            f.pulse = p;
        }
    }
    return f;
}

// ---- what needs painting ----
void Invalidate(const RectF& r) {
    RECT x = Clip(ToRect(r));
    if (Empty(x)) return;
    for (RECT& d : st.dirty)
        if (Overlap(d, x)) {
            d = Union(d, x);
            Wake();
            return;
        }
    st.dirty.push_back(x);
    if (st.dirty.size() > 10) {   // too many pieces: one box round them all
        RECT u = st.dirty[0];
        for (RECT& d : st.dirty) u = Union(u, d);
        st.dirty.assign(1, u);
    }
    Wake();
}

void InvalidateAll() {
    st.all = true;
    st.dirty.clear();
    Wake();
}

void InvalidateCmd(const Cmd& c) {
    RECT r = WinRect(c.b, c.body);
    if (!Empty(r)) Invalidate(ToF(r));
}

void Wake() {
    if (g_wake) SetEvent(g_wake);
}

void Present(const RECT& r) {
    if (!st.wnd || !st.cv.dc || Empty(r)) return;
    HDC dc = GetDC(st.wnd);
    BitBlt(dc, r.left, r.top, r.right - r.left, r.bottom - r.top, st.cv.dc, r.left, r.top, SRCCOPY);
    ReleaseDC(st.wnd, dc);
}

float MaxScroll() { return std::max(0.f, st.contentH - st.bodyR.h); }
gfx::ARGB PickColour() { return HsvToRgb(st.hue, st.sat, st.val); }

namespace {

// ---- the corner light's drift (the kit: only while the window is in use, glides to a stop when left alone) ----
void Ambient() {
    bool on = st.active && !Reduced() && st.anim.motion != drinkkit::Motion::Off && st.wnd;
    if (!on) {
        if (st.driftOn) {
            KillTimer(st.wnd, TIMER_DRIFT);
            st.driftOn = false;
            st.pace = 0;
        }
        return;
    }
    if (!st.driftOn && NowMs() - st.lastInput < drinkkit::ms::DriftIdle) {
        st.lastTick = NowMs();
        st.driftOn = true;
        SetTimer(st.wnd, TIMER_DRIFT, 80, nullptr);
    }
}

void Touch() {
    st.lastInput = NowMs();
    if (!st.driftOn) Ambient();
}

// Only the margins round the cards show the light, so a drift step repaints those strips, not the page.
void InvalidateGlowStrips() {
    float W = (float)st.W, H = (float)st.H, s = st.s;
    float radius = std::max(W, H) * .8f, amp = 46 * s, cx = W * .98f, cy = -H * .04f;
    float left = std::max(st.navR.w + 1, cx - radius - amp - 2), bottom = std::min(H, cy + radius + 2 * amp + 2);
    RectF area{ left, 0, W - left, bottom };
    RectF c = st.cardR;
    c.x -= 3, c.y -= 3, c.w += 6, c.h += 6;
    Invalidate({ area.x, area.y, area.w, std::max(0.f, c.y - area.y) });                           // above the card
    Invalidate({ area.x, c.B(), area.w, std::max(0.f, area.B() - c.B()) });                        // below it
    Invalidate({ area.x, c.y, std::max(0.f, c.x - area.x), c.h });                                  // between the list and the card
    Invalidate({ c.R(), c.y, std::max(0.f, area.R() - c.R()), c.h });                               // right of it
}

// ---- compose one dirty rectangle ----
void PaintRect(const RECT& r, std::vector<RECT>& next) {
    Image& img = *st.cv.img;
    st.anim.BeginFrame();
    PaintBackdrop(img, r);
    if (st.anim.Moving()) next.push_back({ 0, 0, st.W, st.H });   // the light is changing colour
    Paint g(img, true);
    g.Limit(ToF(r));
    ui::Ui u{ g, AppLook(), st.s, !Reduced() };
    for (Cmd& c : st.cmds) {
        RECT w = WinRect(c.b, c.body);
        if (Empty(w) || !Overlap(w, r)) continue;
        st.anim.BeginFrame();
        if (c.body) {
            g.Save();
            g.ClipRect(st.bodyR);
            g.Translate(0, st.bodyR.y - st.scroll);
            c.fn(u);
            g.Restore();
        } else {
            c.fn(u);
        }
        if (st.anim.Moving()) next.push_back(w);
    }
    // the keyboard outline
    if (st.keys.on && !st.focusId.empty()) {
        if (const HitRec* h = HitById(st.focusId)) {
            RECT w = HitWin(*h, 4 * st.s);
            if (Overlap(w, r)) {
                RectF fr = h->r;
                if (h->body) fr.y += st.bodyR.y - st.scroll;
                g.Save();
                if (h->body) g.ClipRect(st.bodyR);
                u.FocusRing(fr, std::min(h->rad, fr.h / 2) + 0.f);
                g.Restore();
            }
        }
    }
    // a name that was cut short, in full
    st.anim.BeginFrame();
    float a = st.anim.To("tip.a", g_tipOn ? 1.f : 0.f, 120, st.now);
    if (a > .01f && !g_tipText.empty() && Overlap(g_tipRect, r)) {
        RectF tr = ToF(g_tipRect);
        tr.y += (1 - a) * 3 * st.s;
        u.g.Fill(tr, 8 * st.s, ui::AlphaMul(u.L.raised, a));
        u.g.Stroke(tr, 8 * st.s, ui::AlphaMul(u.L.edge, a), st.s);
        u.Text(g_tipText, tr.Inset(13 * st.s, 0), ui::AlphaMul(u.L.text, a), 12);
    }
    if (st.anim.Moving()) next.push_back(g_tipRect);
}

// a name or line that was cut short: its tip box under (or over) the thing it belongs to
void SetTip(const HitRec* h) {
    bool want = h && !h->tip.empty() && !st.pickOpen && st.pressId.empty() && NowMs() - st.hoverAt >= 500;
    std::wstring text = want ? h->tip : L"";
    if (want == g_tipOn && (!want || text == g_tipText)) return;
    RECT old = g_tipRect;
    g_tipOn = want;
    if (want) {
        g_tipText = text;
        ui::Ui m{ *new Paint(*st.cv.img), AppLook(), st.s };
        float w = std::min(st.W - 16 * st.s, m.Width(text, 12) + 26 * st.s), hh = 30 * st.s;
        delete &m.g;
        RECT hr = HitWin(*h, 0);
        float x = std::max(8 * st.s, std::min(g_tipX, st.W - w - 8 * st.s)), y = hr.bottom + 6 * st.s;
        if (y + hh > st.H - 8 * st.s) y = hr.top - hh - 6 * st.s;
        g_tipRect = ToRect({ x, y, w, hh });
    }
    Invalidate(ToF(old));
    Invalidate({ (float)g_tipRect.left - 2, (float)g_tipRect.top - 4, (float)(g_tipRect.right - g_tipRect.left) + 4, (float)(g_tipRect.bottom - g_tipRect.top) + 8 });
}

// moves the pixels of the list by dy and asks for the strip that was uncovered
void ScrollPixels(int dy) {
    if (!dy || !st.cv.img) return;
    RECT b = BodyPx();
    int h = b.bottom - b.top, w = b.right - b.left, ady = std::abs(dy);
    for (RECT& d : st.dirty)   // pending repaints inside the list ride along with it
        if (Overlap(d, b)) {
            RECT in{ std::max(d.left, b.left), std::max(d.top, b.top), std::min(d.right, b.right), std::min(d.bottom, b.bottom) };
            d = in;
            d.top -= dy;
            d.bottom -= dy;
            d.top = std::max(d.top, b.top);
            d.bottom = std::min(d.bottom, b.bottom);
        }
    st.dirty.erase(std::remove_if(st.dirty.begin(), st.dirty.end(), Empty), st.dirty.end());
    st.scroll += (float)dy;
    if (ady >= h || w <= 0) {
        Invalidate(ToF(b));
    } else {
        Image& img = *st.cv.img;
        uint8_t* base = (uint8_t*)img.px;
        auto row = [&](int y) { return (uint32_t*)(base + (size_t)y * img.stride) + b.left; };
        if (dy > 0) {
            for (int y = b.top; y < b.bottom - ady; y++) std::memmove(row(y), row(y + ady), (size_t)w * 4);
            Invalidate(ToF({ b.left, b.bottom - ady, b.right, b.bottom }));
        } else {
            for (int y = b.bottom - 1; y >= b.top + ady; y--) std::memmove(row(y), row(y - ady), (size_t)w * 4);
            Invalidate(ToF({ b.left, b.top, b.right, b.top + ady }));
        }
        g_present = Union(g_present, b);
    }
    // the bar's thumb moved too
    Invalidate({ st.cardR.R() - 14 * st.s, st.bodyR.y, 12 * st.s, st.bodyR.h });
}

void UpdateHover() {
    if (!st.wnd) return;
    POINT p;
    GetCursorPos(&p);
    ScreenToClient(st.wnd, &p);
    RECT cr;
    GetClientRect(st.wnd, &cr);
    const HitRec* h = PtInRect(&cr, p) ? HitAt((float)p.x, (float)p.y) : nullptr;
    std::wstring id = h ? h->id : L"";
    if (id.rfind(L"tip:", 0) == 0 || id.rfind(L"pick.shield", 0) == 0 || id == L"pick.panel" || id == L"scroll") {
        // not a control: nothing lights up (its tip may still show)
    }
    std::wstring lit = id;
    if (!h || h->tip.size() || id.rfind(L"tip:", 0) == 0 || id == L"pick.shield" || id == L"pick.panel") lit = L"";
    if (lit != st.hoverId) {
        if (const HitRec* old = HitById(st.hoverId)) Invalidate(ToF(HitWin(*old, 18 * st.s)));
        st.hoverId = lit;
        if (const HitRec* now = HitById(lit)) Invalidate(ToF(HitWin(*now, 18 * st.s)));
    }
    if (h != nullptr && (h->tip.size() || lit != st.tapId)) {
        // the tip waits half a second on the same thing
    }
    static std::wstring tipFor;
    std::wstring key = h ? h->id : L"";
    if (key != tipFor) {
        tipFor = key;
        st.hoverAt = NowMs();
        g_tipX = (float)p.x;
        KillTimer(st.wnd, TIMER_TIP);
        if (h && h->tip.size()) SetTimer(st.wnd, TIMER_TIP, 520, nullptr);
        SetTip(nullptr);
    }
}

void Frame();

}  // namespace

void Wake();

// ---- the frame ----
namespace {

void Frame() {
    if (!st.wnd || !st.cv.img || g_inFrame) return;
    g_inFrame = true;
    st.now = NowMs();
    st.anim.motion = AppSmooth() ? drinkkit::Motion::Snappy : drinkkit::Motion::Off;
    std::vector<RECT> next;
    st.anim.BeginFrame();

    // the side list folding and opening: its width is laid out again for each step
    float nav = st.anim.To("nav", NavTarget(), 180, st.now);
    if (std::fabs(nav - st.navShown) > .01f) {
        st.navShown = nav;
        Rebuild();
        InvalidateAll();
    }
    if (st.anim.Moving()) next.push_back({ 0, 0, st.W, st.H });

    // the list's scroll: an eased target, moved a whole number of pixels per frame
    st.scrollTarget = std::max(0.f, std::min(st.scrollTarget, MaxScroll()));
    st.anim.BeginFrame();
    float sc = st.anim.To("scroll", st.scrollTarget, 260, st.now);
    int dy = (int)std::lround(sc) - (int)std::lround(st.scroll);
    bool scrolled = dy != 0;
    if (scrolled) ScrollPixels(dy);
    bool scrollMoving = st.anim.Moving();
    if (scrolled) UpdateHover();
    if (scrollMoving) next.push_back(RECT{ 0, 0, 0, 0 });   // frames keep coming, nothing extra to paint

    double t0 = 0;
    LARGE_INTEGER q0, q1, qf;
    QueryPerformanceFrequency(&qf);
    QueryPerformanceCounter(&q0);
    (void)t0;
    std::vector<RECT> todo;
    if (st.all) {
        todo.push_back({ 0, 0, st.W, st.H });
        st.all = false;
        st.dirty.clear();
    } else {
        todo.swap(st.dirty);
    }
    bool painted = false;
    for (const RECT& r : todo) {
        if (Empty(r)) continue;
        PaintRect(r, next);
        painted = true;
    }
    RECT show = g_present;
    g_present = RECT{ 0, 0, 0, 0 };
    GdiFlush();
    for (const RECT& r : todo) Present(r);
    if (!Empty(show)) Present(show);
    if (painted || !Empty(show)) {
        QueryPerformanceCounter(&q1);
        double ms = (q1.QuadPart - q0.QuadPart) * 1000.0 / qf.QuadPart, now = (double)q1.QuadPart / qf.QuadPart;
        if (st.stats) {
            st.frameEnds.push_back(now);
            while (!st.frameEnds.empty() && st.frameEnds.front() < now - 1.0) st.frameEnds.erase(st.frameEnds.begin());
            st.frames++;
            if (scrolled) st.scrollFrames++;
            st.msSum += ms;
            st.msMax = std::max(st.msMax, ms);
            if (now - st.lastLog >= 1.0) {
                if (st.frames > 1)
                    Log(L"Settings frames: %d fps, paint avg %.1f ms, max %.1f ms, %d of %d while scrolling", (int)st.frameEnds.size(), st.msSum / st.frames,
                        st.msMax, st.scrollFrames, st.frames);
                st.lastLog = now;
                st.frames = st.scrollFrames = 0;
                st.msSum = st.msMax = 0;
            }
        }
    }
    bool more = false;
    for (const RECT& r : next) {
        if (!Empty(r)) Invalidate(ToF(r));
        more = true;
    }
    if (!st.dirty.empty() || st.all) more = true;
    if (!more && g_wake) ResetEvent(g_wake);
    g_inFrame = false;
}

// Called by a mouse press: shows its effect in the same instant.
void FrameNow() { Frame(); }

// ---- the text boxes ----
void EnsureEditFont() {
    int px = (int)std::lround(14 * 1.1f * st.s);
    if (g_editFont && g_editFontPx == px) return;
    if (g_editFont) DeleteObject(g_editFont);
    const wchar_t* face = gfx::HaveLexend() ? L"Lexend Medium" : L"Segoe UI Variable Text";
    g_editFont = CreateFontW(-px, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, face);
    g_editFontPx = px;
    for (HWND e : { st.edit, st.hexEdit })
        if (e) SendMessageW(e, WM_SETFONT, (WPARAM)g_editFont, TRUE);
}

void EnsureEditBrush() {
    COLORREF c = ToColorRef(AppLook().inner);
    if (g_editBrush && c == g_editBack) return;
    if (g_editBrush) DeleteObject(g_editBrush);
    g_editBrush = CreateSolidBrush(c);
    g_editBack = c;
}

void EndEdit(bool save);
void HexTyped();

LRESULT CALLBACK EditProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_GETDLGCODE: return DLGC_WANTALLKEYS | CallWindowProcW(g_editProc, hwnd, msg, wp, lp);
        case WM_KEYDOWN:
            if (hwnd == st.hexEdit) {
                if (wp == VK_RETURN) {
                    PickDone(true);
                    return 0;
                }
                if (wp == VK_ESCAPE) {
                    PickDone(false);
                    return 0;
                }
                if (wp == VK_TAB) {   // back to the dialog's own controls
                    SetFocus(st.wnd);
                    st.keys.on = true;
                    st.focusId = GetKeyState(VK_SHIFT) < 0 ? L"pick.hue" : L"pick.s0";
                    InvalidateAll();
                    return 0;
                }
                break;
            }
            if (wp == VK_RETURN) {
                EndEdit(true);
                return 0;
            }
            if (wp == VK_ESCAPE) {
                EndEdit(false);
                return 0;
            }
            break;
        case WM_CHAR:
            if (wp == L'\r' || wp == 27 || wp == L'\t') return 0;   // no beep
            break;
        case WM_KILLFOCUS:
            if (hwnd == st.edit) PostMessageW(st.wnd, WM_ENDEDIT, 1, 0);   // clicking elsewhere keeps the name
            break;
    }
    return CallWindowProcW(g_editProc, hwnd, msg, wp, lp);
}

HWND MakeEdit(DWORD extra) {
    HWND e = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | ES_AUTOHSCROLL | extra, 0, 0, 10, 10, st.wnd, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (!e) return nullptr;
    WNDPROC old = (WNDPROC)SetWindowLongPtrW(e, GWLP_WNDPROC, (LONG_PTR)EditProc);
    if (!g_editProc) g_editProc = old;
    EnsureEditBrush();
    EnsureEditFont();
    SendMessageW(e, WM_SETFONT, (WPARAM)g_editFont, FALSE);
    SendMessageW(e, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, 0);
    return e;
}

void PlaceOne(HWND e, const RectF& box, bool inList) {
    if (!e) return;
    if (box.w <= 0) {
        ShowWindow(e, SW_HIDE);
        return;
    }
    float s = st.s;
    int lineH = (int)std::lround(22 * s), padX = (int)std::lround(15 * s);
    float top = inList ? box.y + st.bodyR.y - st.scroll : box.y;
    int x = (int)std::lround(box.x) + padX, y = (int)std::lround(top + (box.h - lineH) / 2), w = std::max(10, (int)std::lround(box.w) - 2 * padX);
    bool visible = !inList || (top + box.h > st.bodyR.y && top < st.bodyR.B());
    SetWindowPos(e, nullptr, x, y, w, lineH, SWP_NOZORDER | SWP_NOACTIVATE | (visible ? SWP_SHOWWINDOW : SWP_HIDEWINDOW));
}

void ShowHex() {
    if (!st.hexEdit) return;
    st.settingHex = true;
    SetWindowTextW(st.hexEdit, AccentHex(PickColour()).c_str());
    st.settingHex = false;
}

void HexTyped() {
    if (st.settingHex || !st.hexEdit) return;
    wchar_t buf[16] = {};
    GetWindowTextW(st.hexEdit, buf, 16);
    ARGB c;
    if (!ParseAccent(buf, c)) return;
    RgbToHsv(c, st.hue, st.sat, st.val);
    AppPreviewAccent(PickColour());
    InvalidateAll();
}

void EndEdit(bool save) {
    if (st.editing.empty()) return;
    std::wstring key = st.editing, text;
    if (st.edit) {
        int n = GetWindowTextLengthW(st.edit);
        text.resize(n + 1);
        GetWindowTextW(st.edit, text.data(), n + 1);
        text.resize(n);
        HWND e = st.edit;
        st.edit = nullptr;
        st.editing.clear();
        if (GetFocus() == e) SetFocus(st.wnd);
        DestroyWindow(e);
    }
    st.editing.clear();
    st.editBox = {};
    if (save) PanelRename(key, text);   // refreshes the page
    else Rebuild();
    InvalidateAll();
}

void PickDrag(const std::wstring& part, float x, float y) {
    const HitRec* h = HitById(part);
    if (!h) return;
    auto c01 = [](float v) { return std::max(0.f, std::min(1.f, v)); };
    if (part == L"pick.sv") {
        st.sat = c01((x - h->r.x) / h->r.w);
        st.val = 1 - c01((y - h->r.y) / h->r.h);
    } else {
        st.hue = std::min(359.9f, c01((y - h->r.y) / h->r.h) * 360.f);
    }
    PickColourChanged();
}

// ---- Settings window frame: the title bar in the theme, accent icon ----
void ApplyFrame() {
    if (!st.wnd) return;
    const Look& L = AppLook();
    BOOL dark = TRUE;
    DwmSetWindowAttribute(st.wnd, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof(dark));
    COLORREF cap = ToColorRef(L.bg), text = ToColorRef(L.text), border = ToColorRef(L.border);
    DwmSetWindowAttribute(st.wnd, 35 /* DWMWA_CAPTION_COLOR */, &cap, sizeof(cap));
    DwmSetWindowAttribute(st.wnd, 36 /* DWMWA_TEXT_COLOR */, &text, sizeof(text));
    DwmSetWindowAttribute(st.wnd, 34 /* DWMWA_BORDER_COLOR */, &border, sizeof(border));
}

// The window's icon follows the accent (the kit's suite rule): the same logo, drawn at the size Windows asks for.
void ApplyIcon() {
    if (!st.wnd) return;
    UINT dpi = GetDpiForWindow(st.wnd);
    int sizes[2] = { GetSystemMetricsForDpi(SM_CXICON, dpi), GetSystemMetricsForDpi(SM_CXSMICON, dpi) };
    for (int i = 0; i < 2; i++) {
        int s = std::max(16, sizes[i]);
        gfx::Image img(s, s);
        gfx::Paint p(img);
        DrawLogo(p, { 0, 0, (float)s, (float)s }, AppLook());
        HICON icon = ImageToIcon(img);
        if (!icon) continue;
        HICON old = (HICON)SendMessageW(st.wnd, WM_SETICON, i == 0 ? ICON_BIG : ICON_SMALL, (LPARAM)icon);
        if (old) DestroyIcon(old);
    }
}

void SaveBounds() {
    if (!st.wnd || IsIconic(st.wnd) || IsZoomed(st.wnd)) return;
    RECT r;
    GetWindowRect(st.wnd, &r);
    std::wstring v = Fmt(L"%ld,%ld,%ld,%ld", r.left, r.top, r.right - r.left, r.bottom - r.top);
    WritePrivateProfileStringW(L"Juice", L"SettingsWindow", v.c_str(), IniFile().c_str());
}

bool LoadBounds(RECT& out) {
    wchar_t buf[64] = {};
    GetPrivateProfileStringW(L"Juice", L"SettingsWindow", L"", buf, 64, IniFile().c_str());
    long x, y, w, h;
    if (swscanf(buf, L"%ld,%ld,%ld,%ld", &x, &y, &w, &h) != 4 || w < 300 || h < 300 || w > 10000 || h > 10000) return false;
    POINT tl{ (LONG)(x + 40), (LONG)(y + 20) };
    if (!MonitorFromPoint(tl, MONITOR_DEFAULTTONULL)) return false;   // that screen is gone
    out = { x, y, x + w, y + h };
    return true;
}

void ResizeTo(int w, int h) {
    st.W = w;
    st.H = h;
    st.s = ScaleNow();
    if (w <= 0 || h <= 0) return;
    st.cv.Ensure(w, h);
    st.navShown = NavTarget();
    st.anim.Set("nav", st.navShown, NowMs());
    Rebuild();
    InvalidateAll();
}

// ---- actions ----
void FocusMove(int dir) {
    int top = TopLayer();
    std::vector<const HitRec*> f;
    for (auto& h : st.hits)
        if (h.focusable && h.layer == top) f.push_back(&h);
    if (f.empty()) return;
    int cur = -1;
    for (size_t i = 0; i < f.size(); i++)
        if (f[i]->id == st.focusId) cur = (int)i;
    int next = cur < 0 ? (dir > 0 ? 0 : (int)f.size() - 1) : (cur + dir + (int)f.size()) % (int)f.size();
    if (const HitRec* old = HitById(st.focusId)) Invalidate(ToF(HitWin(*old, 8 * st.s)));
    st.focusId = f[next]->id;
    const HitRec* h = f[next];
    if (h->body) {   // bring it into view
        float m = 14 * st.s;
        if (h->r.y - m < st.scrollTarget) st.scrollTarget = h->r.y - m;
        else if (h->r.B() + m > st.scrollTarget + st.bodyR.h) st.scrollTarget = h->r.B() + m - st.bodyR.h;
    }
    Invalidate(ToF(HitWin(*h, 8 * st.s)));
}

// Left and Right on a choice (theme, alert, style, swatches) pick the neighbour
bool FocusSide(int dir) {
    size_t i = st.focusId.size();
    while (i > 0 && iswdigit(st.focusId[i - 1])) i--;
    if (i == st.focusId.size() || i == 0) return false;
    std::wstring base = st.focusId.substr(0, i);
    int n = _wtoi(st.focusId.c_str() + i) + dir;
    if (n < 0) return true;
    std::wstring tag = base + std::to_wstring(n);
    if (!HitById(tag)) return true;
    if (const HitRec* old = HitById(st.focusId)) Invalidate(ToF(HitWin(*old, 8 * st.s)));
    st.focusId = tag;
    if (const HitRec* h = HitById(tag)) Invalidate(ToF(HitWin(*h, 8 * st.s)));
    if (base.rfind(L"act:theme:", 0) == 0 || base.rfind(L"act:alert:", 0) == 0 || base.rfind(L"act:style:", 0) == 0 || base.rfind(L"act:wstyle:", 0) == 0 ||
        base.rfind(L"pick.s", 0) == 0)
        Click(tag);
    return true;
}

// ---- the window ----
void StartPacer() {
    if (g_pacer.joinable()) return;
    g_quit = false;
    g_pending = false;
    g_wake = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    HWND wnd = st.wnd;
    g_pacer = std::thread([wnd]() {
        // asleep until something moves, then one frame per screen refresh (DwmFlush returns at each one)
        while (true) {
            WaitForSingleObject(g_wake, INFINITE);
            if (g_quit) return;
            if (DwmFlush() != S_OK) Sleep(8);
            if (g_quit) return;
            if (!g_pending.exchange(true)) PostMessageW(wnd, WM_FRAME, 0, 0);
        }
    });
}

void StopPacer() {
    if (!g_pacer.joinable()) return;
    g_quit = true;
    SetEvent(g_wake);
    g_pacer.join();
    CloseHandle(g_wake);
    g_wake = nullptr;
}

LRESULT CALLBACK Proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_CREATE: SendMessageW(hwnd, WM_CHANGEUISTATE, MAKEWPARAM(UIS_SET, UISF_HIDEFOCUS), 0); return 0;
        case WM_ERASEBKGND: return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps;
            BeginPaint(hwnd, &ps);
            if (st.cv.dc) {
                if (st.all || !st.dirty.empty()) Frame();
                BitBlt(ps.hdc, ps.rcPaint.left, ps.rcPaint.top, ps.rcPaint.right - ps.rcPaint.left, ps.rcPaint.bottom - ps.rcPaint.top, st.cv.dc, ps.rcPaint.left, ps.rcPaint.top, SRCCOPY);
            }
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_FRAME:
            g_pending = false;
            Frame();
            return 0;
        case WM_SIZE:
            if (wp != SIZE_MINIMIZED && st.wnd) {
                RECT r;
                GetClientRect(hwnd, &r);
                if (r.right != st.W || r.bottom != st.H) {
                    ResizeTo(r.right, r.bottom);
                    FrameNow();
                }
            }
            return 0;
        case WM_GETMINMAXINFO: {
            auto* mm = (MINMAXINFO*)lp;
            float s = st.wnd ? ScaleNow() : 1.f;
            mm->ptMinTrackSize.x = (LONG)std::lround(600 * s);
            mm->ptMinTrackSize.y = (LONG)std::lround(460 * s);
            return 0;
        }
        case WM_DPICHANGED: {
            RECT* r = (RECT*)lp;
            SetWindowPos(hwnd, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
            PanelRetheme();
            return 0;
        }
        case WM_EXITSIZEMOVE: SaveBounds(); return 0;
        case WM_ACTIVATE:
            st.active = LOWORD(wp) != WA_INACTIVE;
            st.lastInput = NowMs();
            Ambient();
            return 0;
        case WM_SETCURSOR:
            if (LOWORD(lp) == HTCLIENT) {
                POINT p;
                GetCursorPos(&p);
                ScreenToClient(hwnd, &p);
                const HitRec* h = HitAt((float)p.x, (float)p.y);
                std::wstring t = h ? h->id : L"";
                bool hand = h && !t.empty() && t != L"scroll" && t != L"pick.shield" && t != L"pick.panel" && t.rfind(L"tip:", 0) != 0;
                SetCursor(LoadCursorW(nullptr, t == L"pick.sv" || t == L"pick.hue" ? IDC_CROSS : t.rfind(L"dev:", 0) == 0 ? IDC_SIZENS : hand ? IDC_HAND : IDC_ARROW));
                return TRUE;
            }
            break;
        case WM_MOUSEMOVE: {
            float x = (float)GET_X_LPARAM(lp), y = (float)GET_Y_LPARAM(lp);
            Touch();
            if (!st.hoverTracking) {
                TRACKMOUSEEVENT t{ sizeof(t), TME_LEAVE, hwnd, 0 };
                st.hoverTracking = TrackMouseEvent(&t) != FALSE;
            }
            if (!st.dragPick.empty()) {
                PickDrag(st.dragPick, x, y);
                return 0;
            }
            if (st.dragThumb) {
                float room = (st.bodyR.h - 8 * st.s) - std::max(30 * st.s, (st.bodyR.h - 8 * st.s) * st.bodyR.h / st.contentH);
                float t = room > 0 ? (y - st.dragOffset - st.bodyR.y - 4 * st.s) / room : 0;
                float target = std::max(0.f, std::min(1.f, t)) * MaxScroll();
                st.scrollTarget = target;
                st.anim.Set("scroll", target, NowMs());
                int dy = (int)std::lround(target) - (int)std::lround(st.scroll);
                ScrollPixels(dy);
                Wake();
                return 0;
            }
            if (!st.dragDev.empty()) {
                const float rowH = st.devRowH;
                float cy = y - st.bodyR.y + st.scroll;
                st.dragDevY = std::max(st.devListTop, std::min(st.devListTop + rowH * (st.model.devices.size() - 1), cy - st.dragDevGrab));
                int to = (int)std::lround((st.dragDevY - st.devListTop) / rowH);
                st.dragDevTo = std::max(0, std::min((int)st.model.devices.size() - 1, to));
                Rebuild();
                Invalidate(ToF({ (LONG)st.cardR.x, (LONG)(st.bodyR.y), (LONG)st.cardR.R(), (LONG)st.bodyR.B() }));
                return 0;
            }
            UpdateHover();
            return 0;
        }
        case WM_MOUSELEAVE:
            st.hoverTracking = false;
            if (!st.dragThumb && st.dragPick.empty() && st.dragDev.empty()) {
                if (const HitRec* old = HitById(st.hoverId)) Invalidate(ToF(HitWin(*old, 18 * st.s)));
                st.hoverId.clear();
                SetTip(nullptr);
                Wake();
            }
            return 0;
        case WM_LBUTTONDOWN: {
            float x = (float)GET_X_LPARAM(lp), y = (float)GET_Y_LPARAM(lp);
            Touch();
            st.keys.Mouse();
            if (GetFocus() != hwnd && GetFocus() != st.edit && GetFocus() != st.hexEdit) SetFocus(hwnd);
            if (st.edit && GetFocus() == st.edit) SetFocus(hwnd);
            SetCapture(hwnd);
            const HitRec* h = HitAt(x, y);
            std::wstring id = h ? h->id : L"";
            st.pressId = st.tapId = id;
            st.tapAt = NowMs();
            if (!id.empty() && st.anim.motion != drinkkit::Motion::Off) st.anim.Set(Key(id) + ".p", .55f, st.now);
            if (h) st.focusId = h->focusable ? id : st.focusId;
            SetTip(nullptr);
            if (id == L"pick.sv" || id == L"pick.hue") {
                st.dragPick = id;
                PickDrag(id, x, y);
            } else if (id == L"scroll") {
                float track = st.bodyR.h - 8 * st.s, th = std::max(30 * st.s, track * st.bodyR.h / st.contentH);
                float t = MaxScroll() > 0 ? st.scroll / MaxScroll() : 0;
                float top = st.bodyR.y + 4 * st.s + (track - th) * t;
                if (y >= top && y < top + th) {
                    st.dragThumb = true;
                    st.dragOffset = y - top;
                } else {
                    st.scrollTarget += (y < top ? -1.f : 1.f) * st.bodyR.h * .85f;
                }
                st.pressId.clear();
            } else if (id.rfind(L"dev:", 0) == 0) {
                std::wstring key = id.substr(4);
                for (size_t i = 0; i < st.model.devices.size(); i++)
                    if (st.model.devices[i].key == key) {
                        st.dragDev = key;
                        st.dragDevTo = (int)i;
                        float top = st.devListTop + i * st.devRowH;
                        st.dragDevGrab = (y - st.bodyR.y + st.scroll) - top;
                        st.dragDevY = top;
                    }
                st.pressId.clear();
                Rebuild();
            } else if (h) {
                Invalidate(ToF(HitWin(*h, 18 * st.s)));
            }
            Wake();
            FrameNow();
            return 0;
        }
        case WM_LBUTTONUP: {
            float x = (float)GET_X_LPARAM(lp), y = (float)GET_Y_LPARAM(lp);
            if (GetCapture() == hwnd) ReleaseCapture();
            Touch();
            std::wstring pressed = st.pressId;
            st.pressId.clear();
            if (!st.dragPick.empty()) {
                st.dragPick.clear();
                return 0;
            }
            if (st.dragThumb) {
                st.dragThumb = false;
                UpdateHover();
                return 0;
            }
            if (!st.dragDev.empty()) {
                std::wstring key = st.dragDev;
                int to = st.dragDevTo;
                st.dragDev.clear();
                PanelAction(L"moveto:" + key + L":" + std::to_wstring(to));   // refreshes the page
                InvalidateAll();
                return 0;
            }
            const HitRec* h = HitAt(x, y);
            if (h) Invalidate(ToF(HitWin(*h, 18 * st.s)));
            if (!pressed.empty() && h && h->id == pressed) {
                if (st.anim.motion != drinkkit::Motion::Off) st.pulses[pressed] = NowMs();
                Click(pressed);
            }
            Wake();
            FrameNow();
            return 0;
        }
        case WM_CAPTURECHANGED:
            st.dragThumb = false;
            st.dragPick.clear();
            if (!st.dragDev.empty()) {
                st.dragDev.clear();
                Rebuild();
                InvalidateAll();
            }
            return 0;
        case WM_RBUTTONDOWN:
        case WM_MBUTTONDOWN:
            if (st.keys.on) {
                st.keys.Mouse();
                InvalidateAll();
            }
            break;
        case WM_MOUSEWHEEL: {
            int delta = GET_WHEEL_DELTA_WPARAM(wp);
            Touch();
            if (st.pickOpen) return 0;
            if (GET_KEYSTATE_WPARAM(wp) & MK_CONTROL) {
                PanelAction(delta > 0 ? L"zoomstep:2" : L"zoomstep:0");
                return 0;
            }
            st.scrollTarget -= delta / 120.f * 84 * st.s;
            st.scrollTarget = std::max(0.f, std::min(st.scrollTarget, MaxScroll()));
            Wake();
            return 0;
        }
        case WM_SYSKEYDOWN: st.keys.Key((int)wp, true, false); break;
        case WM_KEYDOWN: {
            bool ctrl = GetKeyState(VK_CONTROL) < 0, shift = GetKeyState(VK_SHIFT) < 0;
            bool win = GetKeyState(VK_LWIN) < 0 || GetKeyState(VK_RWIN) < 0;
            bool was = st.keys.on;
            Touch();
            st.keys.Key((int)wp, false, win);
            if (st.keys.on != was) InvalidateAll();
            if (ctrl && (wp == '0' || wp == VK_NUMPAD0)) {
                PanelAction(L"zoomreset");
                return 0;
            }
            if (ctrl && (wp == VK_OEM_PLUS || wp == VK_ADD)) {
                PanelAction(L"zoomstep:2");
                return 0;
            }
            if (ctrl && (wp == VK_OEM_MINUS || wp == VK_SUBTRACT)) {
                PanelAction(L"zoomstep:0");
                return 0;
            }
            if (st.pickOpen) {
                bool sv = st.focusId == L"pick.sv", hue = st.focusId == L"pick.hue";
                float step = shift ? .1f : .02f;
                if ((sv || hue) && wp >= VK_LEFT && wp <= VK_DOWN) {
                    if (sv && (wp == VK_LEFT || wp == VK_RIGHT)) st.sat = std::max(0.f, std::min(1.f, st.sat + (wp == VK_RIGHT ? step : -step)));
                    else if (sv) st.val = std::max(0.f, std::min(1.f, st.val + (wp == VK_UP ? step : -step)));
                    else st.hue = std::fmod(st.hue + (wp == VK_DOWN || wp == VK_RIGHT ? 1 : -1) * step * 180.f + 360.f, 360.f);
                    PickColourChanged();
                    return 0;
                }
                if (wp == VK_ESCAPE) {
                    PickDone(false);
                    return 0;
                }
                if (wp == VK_RETURN && (st.focusId.empty() || sv || hue)) {
                    PickDone(true);
                    return 0;
                }
            }
            switch (wp) {
                case VK_TAB: FocusMove(shift ? -1 : 1); break;
                case VK_DOWN:
                    if (was && !st.focusId.empty()) FocusMove(1);
                    else st.scrollTarget += 60 * st.s;
                    break;
                case VK_UP:
                    if (was && !st.focusId.empty()) FocusMove(-1);
                    else st.scrollTarget -= 60 * st.s;
                    break;
                case VK_LEFT:
                case VK_RIGHT:
                    if (was && !st.focusId.empty()) FocusSide(wp == VK_RIGHT ? 1 : -1);
                    break;
                case VK_RETURN:
                case VK_SPACE:
                    if (!st.focusId.empty() && st.keys.on) Click(st.focusId);
                    break;
                case VK_PRIOR: st.scrollTarget -= st.bodyR.h * .85f; break;
                case VK_NEXT: st.scrollTarget += st.bodyR.h * .85f; break;
                case VK_HOME: st.scrollTarget = 0; break;
                case VK_END: st.scrollTarget = MaxScroll(); break;
                case VK_ESCAPE:
                    if (st.pickOpen) PickDone(false);
                    else PostMessageW(hwnd, WM_CLOSE, 0, 0);
                    break;
            }
            st.scrollTarget = std::max(0.f, std::min(st.scrollTarget, MaxScroll()));
            Wake();
            return 0;
        }
        case WM_COMMAND:
            if (HIWORD(wp) == EN_CHANGE && (HWND)lp == st.hexEdit && st.hexEdit) HexTyped();
            break;
        case WM_ENDEDIT:
            if (!st.editing.empty()) EndEdit(wp != 0);
            return 0;
        case WM_CTLCOLOREDIT:
            EnsureEditBrush();
            SetTextColor((HDC)wp, ToColorRef(AppLook().text));
            SetBkColor((HDC)wp, g_editBack);
            return (LRESULT)g_editBrush;
        case WM_TIMER:
            if (wp == TIMER_DRIFT) {
                int64_t now = NowMs();
                float dt = std::min(.5f, (now - st.lastTick) / 1000.f);
                st.lastTick = now;
                bool idle = now - st.lastInput >= drinkkit::ms::DriftIdle;
                st.pace = std::max(0.f, std::min(1.f, st.pace + (idle ? -dt : dt) / 1.5f));
                st.phase += dt * st.pace * st.pace * (3 - 2 * st.pace);
                double t = st.phase * 2 * 3.14159265358979;
                st.driftX = (float)std::sin(t / 17);
                st.driftY = (float)std::sin(t / 11);
                InvalidateGlowStrips();
                if (idle && st.pace <= 0) {
                    KillTimer(hwnd, TIMER_DRIFT);
                    st.driftOn = false;
                }
            } else if (wp == TIMER_TIP) {
                KillTimer(hwnd, TIMER_TIP);
                POINT p;
                GetCursorPos(&p);
                ScreenToClient(hwnd, &p);
                SetTip(HitAt((float)p.x, (float)p.y));
                Wake();
            }
            return 0;
        case WM_CLOSE:
            SaveBounds();
            DestroyWindow(hwnd);
            return 0;
        case WM_DESTROY:
            KillTimer(hwnd, TIMER_DRIFT);
            KillTimer(hwnd, TIMER_TIP);
            StopPacer();
            if (HICON a = (HICON)SendMessageW(hwnd, WM_SETICON, ICON_BIG, 0)) DestroyIcon(a);
            if (HICON b = (HICON)SendMessageW(hwnd, WM_SETICON, ICON_SMALL, 0)) DestroyIcon(b);
            st.edit = st.hexEdit = nullptr;
            st.editing.clear();
            st.pickOpen = false;
            st.dragPick.clear();
            st.dragDev.clear();
            st.wnd = nullptr;
            st.cv.Free();
            st.cmds.clear();
            st.prevCmds.clear();
            st.hits.clear();
            st.dirty.clear();
            st.pulses.clear();
            st.anim = drinkkit::Animator();
            st.light = CornerLight();
            st.hoverId.clear();
            st.pressId.clear();
            st.tapId.clear();
            st.focusId.clear();
            st.keys = KeyMode();
            st.scroll = st.scrollTarget = 0;
            st.driftOn = false;
            st.pace = 0;
            g_tipOn = false;
            g_tipText.clear();
            if (g_editFont) DeleteObject(g_editFont);
            if (g_editBrush) DeleteObject(g_editBrush);
            g_editFont = nullptr;
            g_editBrush = nullptr;
            g_editFontPx = 0;
            g_editProc = nullptr;
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

}  // namespace

// ---- pieces the pages call ----
void Rebuild() {
    if (!st.wnd || st.W <= 0) return;
    std::vector<Cmd> old;
    old.swap(st.cmds);
    float oldNav = st.navR.w;
    Build();
    st.scrollTarget = std::max(0.f, std::min(st.scrollTarget, MaxScroll()));
    if (st.scroll > MaxScroll()) {   // the list got shorter: stand at its new end
        st.scroll = MaxScroll();
        st.anim.Set("scroll", st.scroll, NowMs());
        Invalidate(ToF(BodyPx()));
    }
    if (st.all) {
        // everything repaints anyway
    } else if (old.size() != st.cmds.size() || std::fabs(oldNav - st.navR.w) > .5f) {
        InvalidateAll();
    } else {
        for (size_t i = 0; i < old.size(); i++)
            if (old[i].sig != st.cmds[i].sig) {
                InvalidateCmd(old[i]);
                InvalidateCmd(st.cmds[i]);
            }
    }
    PlaceEdits();
    UpdateHover();
}

void PlaceEdits() {
    PlaceOne(st.edit, st.editBox, true);
    PlaceOne(st.hexEdit, st.hexBox, false);
}

void SetSection(int i) {
    if (i < 0 || i >= kSections || i == st.section) return;
    if (!st.editing.empty()) EndEdit(false);
    st.section = i;
    st.scroll = st.scrollTarget = 0;
    st.anim.Set("scroll", 0, NowMs());
    Rebuild();
    InvalidateAll();
}

void StartRename(const std::wstring& key) {
    if (!st.wnd) return;
    if (st.pickOpen) PickDone(false);
    if (!st.editing.empty()) EndEdit(false);
    if (st.section != kDevices) SetSection(kDevices);
    st.editing = key;
    Rebuild();
    // bring the row into view
    for (size_t i = 0; i < st.model.devices.size(); i++)
        if (st.model.devices[i].key == key) {
            float top = st.devListTop + i * st.devRowH;
            if (top < st.scroll || top + st.devRowH > st.scroll + st.bodyR.h) {
                st.scrollTarget = std::max(0.f, top - st.devRowH);
                st.scroll = st.scrollTarget = std::min(st.scrollTarget, MaxScroll());
                st.anim.Set("scroll", st.scroll, NowMs());
                Rebuild();
            }
        }
    st.edit = MakeEdit(0);
    if (!st.edit) {
        st.editing.clear();
        return;
    }
    SendMessageW(st.edit, EM_SETLIMITTEXT, 32, 0);
    SetWindowTextW(st.edit, PanelCurrentName(key).c_str());
    PlaceEdits();
    InvalidateAll();
    FrameNow();
    SetFocus(st.edit);
    SendMessageW(st.edit, EM_SETSEL, 0, -1);
}

void PickOpen() {
    if (!st.wnd || st.pickOpen) return;
    if (!st.editing.empty()) EndEdit(false);
    st.pickOpen = true;
    st.pickOld = AppLook().accent;
    RgbToHsv(st.pickOld, st.hue, st.sat, st.val);
    st.focusId = L"pick.ok";
    st.anim.Set("pk.a", 0, NowMs());
    st.hexEdit = MakeEdit(ES_UPPERCASE);
    if (st.hexEdit) {
        SendMessageW(st.hexEdit, EM_SETLIMITTEXT, 7, 0);
        ShowHex();
    }
    Rebuild();
    PlaceEdits();
    InvalidateAll();
    FrameNow();
}

// OK keeps the colour (saved as Accent=#RRGGBB, so Minibar and the other apps read it the same way); anything
// else puts the old one back.
void PickDone(bool ok) {
    if (!st.pickOpen) return;
    ARGB c = PickColour();
    st.pickOpen = false;
    st.dragPick.clear();
    if (st.hexEdit) {
        HWND e = st.hexEdit;
        st.hexEdit = nullptr;
        if (GetFocus() == e) SetFocus(st.wnd);
        DestroyWindow(e);
    }
    st.focusId = L"ui:picker";
    if (ok) PanelAction(L"accenthex:" + AccentHex(c));
    else AppPreviewAccent(st.pickOld);
    Rebuild();
    InvalidateAll();
}

void PickColourChanged() {
    ShowHex();
    AppPreviewAccent(PickColour());
    Rebuild();
    InvalidateAll();
}

void Click(const std::wstring& id) {
    auto starts = [&](const wchar_t* p) { return id.compare(0, wcslen(p), p) == 0; };
    if (id.empty()) return;
    if (starts(L"act:")) {
        PanelAction(id.substr(4));
    } else if (starts(L"ui:section:")) {
        SetSection(_wtoi(id.c_str() + 11));
    } else if (id == L"ui:fold") {
        st.collapsed = !st.collapsed;
        WritePrivateProfileStringW(L"Juice", L"SideFolded", st.collapsed ? L"1" : L"0", IniFile().c_str());
        Wake();
    } else if (id == L"ui:picker") {
        PickOpen();
    } else if (starts(L"ui:rename:")) {
        StartRename(id.substr(10));
    } else if (id == L"pick.ok") {
        PickDone(true);
    } else if (id == L"pick.cancel" || id == L"pick.shield") {
        PickDone(false);
    } else if (id == L"pick.old") {
        RgbToHsv(st.pickOld, st.hue, st.sat, st.val);
        PickColourChanged();
    } else if (starts(L"pick.s")) {
        int i = _wtoi(id.c_str() + 6);
        if (i >= 0 && i < (int)AccentSwatches().size()) {
            RgbToHsv(AccentSwatches()[i], st.hue, st.sat, st.val);
            PickColourChanged();
        }
    }
}

}  // namespace panel

// ================================================================== what the rest of Juice calls

using namespace panel;

void PanelOpen(const std::wstring& renameKey) {
    HINSTANCE inst = GetModuleHandleW(nullptr);
    if (!st.wnd) {
        static bool registered = false;
        if (!registered) {
            WNDCLASSEXW wc{ sizeof(wc) };
            wc.lpfnWndProc = Proc;
            wc.hInstance = inst;
            wc.lpszClassName = kClass;
            wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
            wc.hIcon = (HICON)LoadImageW(inst, MAKEINTRESOURCEW(1), IMAGE_ICON, 0, 0, LR_DEFAULTSIZE);
            wc.hIconSm = (HICON)LoadImageW(inst, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0);
            registered = RegisterClassExW(&wc) != 0;
        }
        RECT r;
        if (!LoadBounds(r)) {
            POINT pt;
            GetCursorPos(&pt);
            HMONITOR mon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
            MONITORINFO mi{ sizeof(mi) };
            GetMonitorInfoW(mon, &mi);
            UINT dpiX = 96, dpiY = 96;
            using DpiFn = HRESULT(WINAPI*)(HMONITOR, int, UINT*, UINT*);
            if (HMODULE shcore = LoadLibraryW(L"shcore.dll")) {
                if (auto fn = (DpiFn)GetProcAddress(shcore, "GetDpiForMonitor")) fn(mon, 0, &dpiX, &dpiY);
                FreeLibrary(shcore);
            }
            float zoom = AppZoom() / 100.f;
            int workW = mi.rcWork.right - mi.rcWork.left, workH = mi.rcWork.bottom - mi.rcWork.top;
            int w = std::min((int)std::lround(900 * dpiX / 96.f * zoom), workW * 9 / 10);
            int h = std::min((int)std::lround(640 * dpiX / 96.f * zoom), workH * 9 / 10);
            r = { mi.rcWork.left + (workW - w) / 2, mi.rcWork.top + (workH - h) / 2, 0, 0 };
            r.right = r.left + w;
            r.bottom = r.top + h;
        }
        st.model = BuildPanelModel();
        st.section = kGeneral;
        wchar_t fold[8] = {};
        GetPrivateProfileStringW(L"Juice", L"SideFolded", L"0", fold, 8, IniFile().c_str());
        st.collapsed = fold[0] == L'1';
        st.stats = GetPrivateProfileIntW(L"Juice", L"FrameStats", 0, IniFile().c_str()) != 0;
        st.all = true;
        st.dirty.clear();
        st.active = true;
        st.lastInput = NowMs();
        st.phase = 0;
        st.driftX = st.driftY = 0;
        st.navShown = st.collapsed ? 56.f : 188.f;
        st.wnd = CreateWindowExW(0, kClass, L"Juice", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, r.left, r.top, r.right - r.left, r.bottom - r.top, nullptr, nullptr, inst,
                                 nullptr);
        if (!st.wnd) return;
        ApplyFrame();   // before it shows: no white title bar first
        ApplyIcon();
        RECT cr;
        GetClientRect(st.wnd, &cr);
        StartPacer();
        ResizeTo(cr.right, cr.bottom);
        ShowWindow(st.wnd, SW_SHOWNORMAL);
        FrameNow();
        Ambient();
    } else {
        if (IsIconic(st.wnd)) ShowWindow(st.wnd, SW_RESTORE);
        ShowWindow(st.wnd, SW_SHOW);
    }
    SetForegroundWindow(st.wnd);
    if (GetFocus() != st.edit) SetFocus(st.wnd);
    if (!renameKey.empty()) StartRename(renameKey);
}

void PanelRefresh() {
    if (!st.wnd) return;
    st.model = BuildPanelModel();
    if (!st.editing.empty()) {
        bool still = false;
        for (auto& d : st.model.devices) still |= d.key == st.editing;
        if (!still) EndEdit(false);
    }
    st.anim.motion = AppSmooth() ? drinkkit::Motion::Snappy : drinkkit::Motion::Off;
    Rebuild();
    Wake();
}

// Theme, accent, zoom or screen scale changed: colours, sizes and the icon all follow.
void PanelRetheme() {
    if (!st.wnd) return;
    ApplyFrame();
    ApplyIcon();
    EnsureEditBrush();
    st.s = ScaleNow();
    EnsureEditFont();
    for (HWND e : { st.edit, st.hexEdit })
        if (e) InvalidateRect(e, nullptr, TRUE);
    st.model = BuildPanelModel();
    st.navShown = NavTarget();
    st.anim.Set("nav", st.navShown, NowMs());
    Rebuild();
    InvalidateAll();
    Ambient();
    SetWindowPos(st.wnd, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
}

bool PanelIsOpen() { return st.wnd != nullptr; }

void PanelDestroy() {
    if (st.wnd) {
        SaveBounds();
        DestroyWindow(st.wnd);
    }
}
