// The Settings window ("Open Juice"): one centred column of glass cards drawn by view.cpp's PanelPage, the
// same code the Linux render checks draw. Only the rename field is a real Windows control.
//
// Focus rings: shown only after Tab or an arrow key and hidden again on any mouse press (KeyMode), so
// Windows handing focus around (activation, a menu closing) never leaves a stray outline. There are no
// child buttons, so Windows has no focus rectangle of its own to draw either.
#include "common.h"

#include <dwmapi.h>
#include <windowsx.h>

#include <algorithm>
#include <cmath>

namespace {

const wchar_t kClass[] = L"JuiceSettings";
const UINT_PTR kAnimTimer = 1;
const UINT_PTR kWarmTimer = 2;   // draws the kept page picture a moment after things settle

struct State {
    HWND wnd = nullptr, edit = nullptr;
    WNDPROC editProc = nullptr;
    HFONT editFont = nullptr;
    int editFontPx = 0;
    HBRUSH editBrush = nullptr;
    COLORREF editBack = 0;
    Canvas32 cv;
    PanelModel model;
    PanelVisual v;
    std::vector<Hit> hits;
    float contentH = 0;
    float scrollTarget = 0;
    std::wstring editing;      // key of the device being renamed
    std::wstring hoverTag, pressTag;
    KeyMode keys;
    bool tracking = false;
    bool dragThumb = false;
    float dragOffset = 0;
    std::map<std::wstring, float> toggleTarget;
    // the custom colour sheet
    ColourPick pick;
    HWND hexEdit = nullptr;
    bool settingHex = false;     // our own SetWindowText: not the person typing
    std::wstring dragPick;       // "pick:sv" / "pick:hue" while the mouse drags in it
    // animation clock
    bool animOn = false;
    bool othersMoving = false;   // a hover fade or a switch knob moved on the last step (not just the scroll)
    LARGE_INTEGER lastStep{};
    // [Juice] FrameStats=1 in settings.ini: frame timings in a corner and in the log
    bool frameStats = false;
    std::vector<double> frameEnds;   // seconds, last second of frames
    double frameMsSum = 0, frameMsMax = 0, lastStatsLog = 0;
    int frameCount = 0, cachedCount = 0;
} g;

std::wstring IniFile() { return DataDir() + L"\\settings.ini"; }

int Dpi() {
    int d = g.wnd ? (int)GetDpiForWindow(g.wnd) : 96;
    return d > 0 ? d : 96;
}
float Scale() { return Dpi() / 96.f * AppZoom() / 100.f; }

int ClientW() {
    RECT r;
    GetClientRect(g.wnd, &r);
    return r.right;
}
int ClientH() {
    RECT r;
    GetClientRect(g.wnd, &r);
    return r.bottom;
}

float MaxScroll() { return std::max(0.f, g.contentH - ClientH()); }

double Now() {
    static LARGE_INTEGER f{};
    if (!f.QuadPart) QueryPerformanceFrequency(&f);
    LARGE_INTEGER c;
    QueryPerformanceCounter(&c);
    return (double)c.QuadPart / (double)f.QuadPart;
}

// Starts the frame clock unless it is already running. Calling SetTimer again on a running timer restarts
// its countdown, and a mouse wheel or touchpad sends far more than 60 messages a second, so 1.6.1 kept
// pushing the next frame back for as long as the scrolling went on (the 10 fps). 10 ms rather than 16:
// Windows rounds a timer up to its 15.6 ms tick, and 16 became 31 ms, about 32 frames a second at best.
void StartAnim() {
    if (!g.wnd || g.animOn) return;
    g.animOn = true;
    QueryPerformanceCounter(&g.lastStep);
    KillTimer(g.wnd, kWarmTimer);
    SetTimer(g.wnd, kAnimTimer, 10, nullptr);
}

void StopAnim() {
    if (g.wnd) KillTimer(g.wnd, kAnimTimer);
    g.animOn = false;
}

// The switches' real states; their knobs glide there (or jump with Smooth off).
void UpdateToggleTargets() {
    const PanelModel& m = g.model;
    g.toggleTarget = { { L"widget", m.widget ? 1.f : 0.f },   { L"ontop", m.onTop ? 1.f : 0.f },
                       { L"names", m.names ? 1.f : 0.f },     { L"smooth", m.smooth ? 1.f : 0.f },
                       { L"autostart", m.autostart ? 1.f : 0.f } };
    bool moving = false;
    for (auto& [tag, t] : g.toggleTarget) {
        auto it = g.v.toggle.find(tag);
        if (it == g.v.toggle.end() || !AppSmooth()) g.v.toggle[tag] = t;
        else if (std::fabs(it->second - t) > 0.001f) moving = true;
    }
    if (moving) StartAnim();
}

// One frame of hover fades, switch knobs and smooth scrolling. False when everything has arrived.
bool StepAnim() {
    bool smooth = AppSmooth();
    bool moving = false;
    // The easing factors were tuned per 16 ms frame; scaled by the real time since the last step, so the
    // glides take the same time however often frames come.
    LARGE_INTEGER now, f;
    QueryPerformanceCounter(&now);
    QueryPerformanceFrequency(&f);
    double dtMs = g.lastStep.QuadPart ? (now.QuadPart - g.lastStep.QuadPart) * 1000.0 / f.QuadPart : 16.0;
    g.lastStep = now;
    float frames = (float)std::max(0.25, std::min(4.0, dtMs / 16.0));
    auto approach = [&](float& v, float t, float k) {
        if (!smooth || std::fabs(t - v) < 0.01f) v = t;
        else {
            v += (t - v) * (1 - std::pow(1 - k, frames));
            moving = true;
        }
    };
    for (auto it = g.v.hover.begin(); it != g.v.hover.end();) {
        float t = it->first == g.hoverTag ? 1.f : 0.f;
        approach(it->second, t, 0.35f);
        if (it->second <= 0 && t == 0) it = g.v.hover.erase(it);
        else ++it;
    }
    if (!g.hoverTag.empty() && !g.v.hover.count(g.hoverTag)) {
        g.v.hover[g.hoverTag] = smooth ? 0.f : 1.f;
        moving |= smooth;
    }
    for (auto& [tag, t] : g.toggleTarget) approach(g.v.toggle[tag], t, 0.3f);
    g.othersMoving = moving;
    g.scrollTarget = std::max(0.f, std::min(g.scrollTarget, MaxScroll()));
    float before = g.v.scrollY;
    if (!smooth || std::fabs(g.scrollTarget - g.v.scrollY) < 0.5f) g.v.scrollY = g.scrollTarget;
    else {
        g.v.scrollY += (g.scrollTarget - g.v.scrollY) * (1 - std::pow(1 - 0.3f, frames));
        moving = true;
    }
    (void)before;
    return moving;
}

// ---- rename field -------------------------------------------------------------------------------------

void EndEdit(bool save);
void PickDone(bool ok);

LRESULT CALLBACK EditProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_GETDLGCODE:
            return DLGC_WANTALLKEYS | CallWindowProcW(g.editProc, hwnd, msg, wp, lp);
        case WM_KEYDOWN:
            if (hwnd == g.hexEdit) {
                if (wp == VK_RETURN) {
                    PickDone(true);
                    return 0;
                }
                if (wp == VK_ESCAPE) {
                    PickDone(false);
                    return 0;
                }
                if (wp == VK_TAB) {   // back to the sheet's own controls
                    SetFocus(g.wnd);
                    g.keys.on = true;
                    g.v.focused = GetKeyState(VK_SHIFT) < 0 ? L"pick:hue" : L"pick:sw:0";
                    InvalidateRect(g.wnd, nullptr, FALSE);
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
    }
    return CallWindowProcW(g.editProc, hwnd, msg, wp, lp);
}

void EnsureEditFont(float s) {
    int px = (int)std::lround(13.5f * s);
    if (g.editFont && g.editFontPx == px) return;
    if (g.editFont) DeleteObject(g.editFont);
    const wchar_t* face = gfx::HaveLexend() ? L"Lexend Medium" : L"Segoe UI Variable Text";
    g.editFont = CreateFontW(-px, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS,
                             CLEARTYPE_QUALITY, DEFAULT_PITCH, face);
    g.editFontPx = px;
    if (g.edit) SendMessageW(g.edit, WM_SETFONT, (WPARAM)g.editFont, TRUE);
}

void EnsureEditBrush() {
    COLORREF c = ToColorRef(gfx::Over(AppLook().canvasTop, AppLook().field));
    if (g.editBrush && c == g.editBack) return;
    if (g.editBrush) DeleteObject(g.editBrush);
    g.editBrush = CreateSolidBrush(c);
    g.editBack = c;
}

// The field sits inside the box PanelPage drew for it, moving with the scroll.
void PlaceEdit() {
    if (!g.edit) return;
    float s = Scale();
    gfx::RectF b = g.v.editBox;
    if (b.w <= 0) {
        ShowWindow(g.edit, SW_HIDE);
        return;
    }
    EnsureEditFont(s);
    int padX = (int)std::lround(11 * s);
    int lineH = (int)std::lround(20 * s);
    int x = (int)std::lround(b.x) + padX;
    int y = (int)std::lround(b.y - g.v.scrollY + (b.h - lineH) / 2);
    int w = std::max(10, (int)std::lround(b.w) - padX * 2);
    SetWindowPos(g.edit, nullptr, x, y, w, lineH, SWP_NOZORDER | SWP_NOACTIVATE | SWP_SHOWWINDOW);
}

void StartEdit(const std::wstring& key) {
    if (!g.wnd) return;
    if (g.pick.open) PickDone(false);
    if (!g.editing.empty()) EndEdit(false);
    g.editing = key;
    g.edit = CreateWindowExW(0, L"EDIT", PanelCurrentName(key).c_str(), WS_CHILD | ES_AUTOHSCROLL, 0, 0, 10, 10, g.wnd, nullptr,
                             GetModuleHandleW(nullptr), nullptr);
    if (!g.edit) {
        g.editing.clear();
        return;
    }
    g.editProc = (WNDPROC)SetWindowLongPtrW(g.edit, GWLP_WNDPROC, (LONG_PTR)EditProc);
    SendMessageW(g.edit, EM_SETLIMITTEXT, 32, 0);
    EnsureEditBrush();
    EnsureEditFont(Scale());
    SendMessageW(g.edit, WM_SETFONT, (WPARAM)g.editFont, FALSE);
    SendMessageW(g.edit, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, 0);
    InvalidateRect(g.wnd, nullptr, FALSE);
    UpdateWindow(g.wnd);   // lays out the row, so the field lands in its box
    PlaceEdit();
    SetFocus(g.edit);
    SendMessageW(g.edit, EM_SETSEL, 0, -1);
}

void EndEdit(bool save) {
    if (g.editing.empty()) return;
    std::wstring key = g.editing, text;
    if (g.edit) {
        int n = GetWindowTextLengthW(g.edit);
        text.resize(n + 1);
        GetWindowTextW(g.edit, text.data(), n + 1);
        text.resize(n);
        HWND e = g.edit;
        g.edit = nullptr;
        if (GetFocus() == e) SetFocus(g.wnd);
        DestroyWindow(e);
    }
    g.editing.clear();
    g.v.editBox = {};
    if (save) PanelRename(key, text);   // refreshes the page
    else InvalidateRect(g.wnd, nullptr, FALSE);
}

// ---- the custom colour sheet ------------------------------------------------------------------------------

gfx::ARGB PickColour() { return HsvToRgb(g.pick.hue, g.pick.sat, g.pick.val); }

// The #RRGGBB field: a real text box inside the box the sheet drew for it.
void PlaceHex() {
    if (!g.hexEdit) return;
    gfx::RectF b = g.v.hexBox;
    if (b.w <= 0) {
        ShowWindow(g.hexEdit, SW_HIDE);
        return;
    }
    float s = std::min(Scale(), b.h / 34.f);
    EnsureEditFont(s);
    int padX = (int)std::lround(11 * s), lineH = (int)std::lround(20 * s);
    int x = (int)std::lround(b.x) + padX;
    int y = (int)std::lround(b.y - g.v.scrollY + (b.h - lineH) / 2);
    int w = std::max(10, (int)std::lround(b.w) - padX * 2);
    SetWindowPos(g.hexEdit, nullptr, x, y, w, lineH, SWP_NOZORDER | SWP_NOACTIVATE | SWP_SHOWWINDOW);
}

void ShowHex() {
    if (!g.hexEdit) return;
    g.settingHex = true;
    SetWindowTextW(g.hexEdit, AccentHex(PickColour()).c_str());
    g.settingHex = false;
}

// Typing in the field: a whole #RRGGBB (or RRGGBB) moves the square and the strip to it.
void HexTyped() {
    if (g.settingHex || !g.hexEdit) return;
    wchar_t buf[16] = {};
    GetWindowTextW(g.hexEdit, buf, 16);
    gfx::ARGB c;
    if (!ParseAccent(buf, c)) return;
    RgbToHsv(c, g.pick.hue, g.pick.sat, g.pick.val);
    InvalidateRect(g.wnd, nullptr, FALSE);
}

void PickOpen() {
    if (!g.wnd || g.pick.open) return;
    EndEdit(false);
    g.pick.open = true;
    RgbToHsv(AppLook().accent, g.pick.hue, g.pick.sat, g.pick.val);
    g.v.focused = L"pick:ok";
    g.hexEdit = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | ES_AUTOHSCROLL | ES_UPPERCASE, 0, 0, 10, 10, g.wnd, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (g.hexEdit) {
        if (!g.editProc) g.editProc = (WNDPROC)GetWindowLongPtrW(g.hexEdit, GWLP_WNDPROC);
        SetWindowLongPtrW(g.hexEdit, GWLP_WNDPROC, (LONG_PTR)EditProc);
        SendMessageW(g.hexEdit, EM_SETLIMITTEXT, 7, 0);
        EnsureEditBrush();
        EnsureEditFont(Scale());
        SendMessageW(g.hexEdit, WM_SETFONT, (WPARAM)g.editFont, FALSE);
        SendMessageW(g.hexEdit, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, 0);
        ShowHex();
    }
    InvalidateRect(g.wnd, nullptr, FALSE);
    UpdateWindow(g.wnd);
    PlaceHex();
}

// OK keeps the colour (saved as Accent=#RRGGBB, so Minibar and the other apps read it the same way).
void PickDone(bool ok) {
    if (!g.pick.open) return;
    gfx::ARGB c = PickColour();
    g.pick.open = false;
    g.dragPick.clear();
    if (g.hexEdit) {
        HWND e = g.hexEdit;
        g.hexEdit = nullptr;
        if (GetFocus() == e) SetFocus(g.wnd);
        DestroyWindow(e);
    }
    g.v.focused = CustomAccentTag();
    g.v.hexBox = g.v.pickSV = g.v.pickHue = {};
    if (ok) PanelAction(L"accenthex:" + AccentHex(c));
    else InvalidateRect(g.wnd, nullptr, FALSE);
}

// The mouse in the square (saturation across, brightness down) or the strip (hue down).
void PickDrag(const std::wstring& part, int x, int y) {
    float cy = y + g.v.scrollY;
    auto clamp01 = [](float v) { return std::max(0.f, std::min(1.f, v)); };
    if (part == L"pick:sv" && g.v.pickSV.w > 0) {
        g.pick.sat = clamp01((x - g.v.pickSV.x) / g.v.pickSV.w);
        g.pick.val = 1 - clamp01((cy - g.v.pickSV.y) / g.v.pickSV.h);
    } else if (part == L"pick:hue" && g.v.pickHue.h > 0) {
        g.pick.hue = std::min(359.9f, clamp01((cy - g.v.pickHue.y) / g.v.pickHue.h) * 360.f);
    } else {
        return;
    }
    ShowHex();
    InvalidateRect(g.wnd, nullptr, FALSE);
}

// ---- hits, focus, actions -------------------------------------------------------------------------------

const Hit* HitAt(int x, int y) {
    float cy = y + g.v.scrollY;
    for (auto it = g.hits.rbegin(); it != g.hits.rend(); ++it)
        if (it->r.Has((float)x, cy)) return &*it;
    return nullptr;
}

gfx::RectF Thumb() { return ScrollThumb((float)ClientW(), (float)ClientH(), g.contentH, g.v.scrollY, Scale()); }

bool OnScrollBar(int x) { return g.contentH > ClientH() + 0.5f && x >= ClientW() - 14 * Scale(); }

std::wstring TagAt(int x, int y) {
    if (OnScrollBar(x)) return L"scroll";
    const Hit* h = HitAt(x, y);
    return h ? h->tag : L"";
}

void ScrollIntoView(const gfx::RectF& r) {
    float m = 14 * Scale(), vh = (float)ClientH();
    if (r.y - m < g.scrollTarget) g.scrollTarget = r.y - m;
    else if (r.B() + m > g.scrollTarget + vh) g.scrollTarget = r.B() + m - vh;
    g.scrollTarget = std::max(0.f, std::min(g.scrollTarget, MaxScroll()));
    StartAnim();
}

void Activate(const std::wstring& tag) {
    auto starts = [&](const wchar_t* p) { return tag.compare(0, wcslen(p), p) == 0; };
    if (tag.empty() || tag == L"scroll") return;
    if (tag == CustomAccentTag()) PickOpen();
    else if (starts(L"pick:sw:")) {
        int i = _wtoi(tag.c_str() + 8);
        if (i >= 0 && i < (int)AccentPresets().size()) {
            RgbToHsv(AccentPresets()[i].color, g.pick.hue, g.pick.sat, g.pick.val);
            ShowHex();
            InvalidateRect(g.wnd, nullptr, FALSE);
        }
    } else if (tag == L"pick:ok") PickDone(true);
    else if (tag == L"pick:cancel") PickDone(false);
    else if (tag == L"pick:hex") {
        if (g.hexEdit) {
            SetFocus(g.hexEdit);
            SendMessageW(g.hexEdit, EM_SETSEL, 0, -1);
        }
    } else if (starts(L"pick:")) {   // the square, the strip, the sheet, the dimmed page: nothing to do on a click
    } else if (starts(L"rename:")) StartEdit(tag.substr(7));
    else if (starts(L"save:")) EndEdit(true);
    else if (starts(L"cancel:")) EndEdit(false);
    else PanelAction(tag);
}

void MoveFocus(int dir) {
    std::vector<const Hit*> f;
    for (auto& h : g.hits)
        if (h.focusable) f.push_back(&h);
    if (f.empty()) return;
    int cur = -1;
    for (size_t i = 0; i < f.size(); i++)
        if (f[i]->tag == g.v.focused) cur = (int)i;
    int next = cur < 0 ? (dir > 0 ? 0 : (int)f.size() - 1) : (cur + dir + (int)f.size()) % (int)f.size();
    g.v.focused = f[next]->tag;
    ScrollIntoView(f[next]->r);
}

// Left / Right inside a row of choices (theme, accent, zoom, icons, alert) picks the neighbour.
bool MoveInGroup(int dir) {
    size_t colon = g.v.focused.rfind(L':');
    if (colon == std::wstring::npos) return false;
    std::wstring base = g.v.focused.substr(0, colon + 1);
    if (base == L"rename:" || base == L"hide:" || base == L"show:" || base == L"save:" || base == L"cancel:") return false;
    std::wstring num = g.v.focused.substr(colon + 1);
    if (num.empty() || !iswdigit(num[0])) return false;
    int i = _wtoi(num.c_str()) + dir;
    std::wstring tag = base + std::to_wstring(i);
    // the theme cards are shown in the order OLED, Dark, Light (theme numbers 1, 0, 2)
    if (base == L"theme:") {
        const int order[3] = { 1, 0, 2 };
        int at = 0;
        for (int k = 0; k < 3; k++)
            if (order[k] == _wtoi(num.c_str())) at = k;
        at += dir;
        if (at < 0 || at > 2) return true;
        tag = base + std::to_wstring(order[at]);
    }
    for (auto& h : g.hits)
        if (h.tag == tag) {
            g.v.focused = tag;
            // moving onto the "+" only focuses it; Enter or Space opens the picker
            if (tag != CustomAccentTag() && base != L"pick:sw:") Activate(tag);
            else if (base == L"pick:sw:") Activate(tag);
            return true;
        }
    return true;
}

void SetHover(const std::wstring& tag) {
    if (tag == g.hoverTag) return;
    g.hoverTag = tag;
    StartAnim();
}

// ---- window -------------------------------------------------------------------------------------------

// Title bar in the theme: dark or light caption in the page's top colour, its text colour, and a solid
// outline (Windows draws a see-through one as solid, which shows as a bright line: blend it first).
void ApplyFrame() {
    if (!g.wnd) return;
    const Look& L = AppLook();
    BOOL dark = L.light ? FALSE : TRUE;
    DwmSetWindowAttribute(g.wnd, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof(dark));
    COLORREF cap = ToColorRef(gfx::Over(gfx::Argb(255, 0, 0, 0), L.canvasTop));
    DwmSetWindowAttribute(g.wnd, 35 /* DWMWA_CAPTION_COLOR */, &cap, sizeof(cap));
    COLORREF text = ToColorRef(L.text);
    DwmSetWindowAttribute(g.wnd, 36 /* DWMWA_TEXT_COLOR */, &text, sizeof(text));
    COLORREF border = ToColorRef(gfx::Over(gfx::Over(gfx::Argb(255, 0, 0, 0), L.canvasTop), L.border));
    DwmSetWindowAttribute(g.wnd, 34 /* DWMWA_BORDER_COLOR */, &border, sizeof(border));
}

void PaintNow(HDC dc) {
    int w = ClientW(), h = ClientH();
    if (w <= 0 || h <= 0) return;
    if (!g.cv.Ensure(w, h)) return;
    g.model.editing = g.editing;
    g.model.pick = g.pick;
    g.v.keyboard = g.keys.on;
    g.v.pressed = (!g.pressTag.empty() && g.pressTag == g.hoverTag) ? g.pressTag : L"";
    // only the scroll position moving: the kept page picture, laid over the background at the new offset
    bool scrolling = g.dragThumb || (g.animOn && std::fabs(g.scrollTarget - g.v.scrollY) >= 0.5f);
    g.v.fast = scrolling && !g.othersMoving && g.editing.empty() && !g.pick.open;
    double t0 = g.frameStats ? Now() : 0;
    float before = g.v.scrollY;
    PaintPanel(*g.cv.img, g.model, AppLook(), Scale(), g.hits, g.v, g.contentH);
    if (g.v.scrollY != before) g.scrollTarget = std::min(g.scrollTarget, MaxScroll());
    GdiFlush();
    BitBlt(dc, 0, 0, w, h, g.cv.dc, 0, 0, SRCCOPY);
    if (g.frameStats) {
        double t1 = Now(), ms = (t1 - t0) * 1000;
        g.frameEnds.push_back(t1);
        while (!g.frameEnds.empty() && g.frameEnds.front() < t1 - 1.0) g.frameEnds.erase(g.frameEnds.begin());
        g.frameCount++;
        g.frameMsSum += ms;
        g.frameMsMax = std::max(g.frameMsMax, ms);
        if (g.v.usedCache) g.cachedCount++;
        if (t1 - g.lastStatsLog >= 1.0) {
            if (g.frameCount > 1)
                Log(L"Settings frames: %d fps, paint avg %.1f ms, max %.1f ms, %d of %d from the kept picture", (int)g.frameEnds.size(),
                    g.frameMsSum / g.frameCount, g.frameMsMax, g.cachedCount, g.frameCount);
            g.v.stats = Fmt(L"%d fps   paint %.1f ms avg, %.1f max   %s", (int)g.frameEnds.size(), g.frameMsSum / std::max(1, g.frameCount),
                            g.frameMsMax, g.v.usedCache ? L"kept picture" : L"drawn");
            g.lastStatsLog = t1;
            g.frameCount = g.cachedCount = 0;
            g.frameMsSum = g.frameMsMax = 0;
        }
    }
    if (!g.editing.empty()) PlaceEdit();
    if (g.pick.open) PlaceHex();
}

void SaveBounds() {
    if (!g.wnd || IsIconic(g.wnd) || IsZoomed(g.wnd)) return;
    RECT r;
    GetWindowRect(g.wnd, &r);
    std::wstring v = Fmt(L"%ld,%ld,%ld,%ld", r.left, r.top, r.right - r.left, r.bottom - r.top);
    WritePrivateProfileStringW(L"Juice", L"SettingsWindow", v.c_str(), IniFile().c_str());
}

bool LoadBounds(RECT& out) {
    wchar_t buf[64] = {};
    GetPrivateProfileStringW(L"Juice", L"SettingsWindow", L"", buf, 64, IniFile().c_str());
    long x, y, w, h;
    if (swscanf(buf, L"%ld,%ld,%ld,%ld", &x, &y, &w, &h) != 4 || w < 200 || h < 200 || w > 10000 || h > 10000) return false;
    RECT r{ x, y, x + w, y + h };
    POINT tl{ x + 40, y + 20 };
    if (!MonitorFromPoint(tl, MONITOR_DEFAULTTONULL)) return false;   // that screen is gone
    out = r;
    return true;
}

LRESULT CALLBACK Proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_CREATE:
            SendMessageW(hwnd, WM_CHANGEUISTATE, MAKEWPARAM(UIS_SET, UISF_HIDEFOCUS), 0);
            return 0;
        case WM_ERASEBKGND: {
            // The page colour, so a resize or the first frame never flashes white.
            RECT r;
            GetClientRect(hwnd, &r);
            HBRUSH b = CreateSolidBrush(ToColorRef(gfx::Over(gfx::Argb(255, 0, 0, 0), AppLook().canvasTop)));
            FillRect((HDC)wp, &r, b);
            DeleteObject(b);
            return 1;
        }
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC dc = BeginPaint(hwnd, &ps);
            PaintNow(dc);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_SIZE:
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        case WM_GETMINMAXINFO: {
            auto* mm = (MINMAXINFO*)lp;
            int dpi = g.wnd ? Dpi() : 96;
            mm->ptMinTrackSize.x = MulDiv(420, dpi, 96);
            mm->ptMinTrackSize.y = MulDiv(480, dpi, 96);
            return 0;
        }
        case WM_DPICHANGED: {
            RECT* r = (RECT*)lp;
            SetWindowPos(hwnd, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        case WM_EXITSIZEMOVE:
            SaveBounds();
            return 0;
        case WM_SETCURSOR:
            if (LOWORD(lp) == HTCLIENT) {
                POINT p;
                GetCursorPos(&p);
                ScreenToClient(hwnd, &p);
                std::wstring t = TagAt(p.x, p.y);
                bool hand = !t.empty() && t != L"scroll" && t != L"pick:back" && t != L"pick:sheet";
                SetCursor(LoadCursorW(nullptr, t == L"pick:sv" || t == L"pick:hue" ? IDC_CROSS : hand ? IDC_HAND : IDC_ARROW));
                return TRUE;
            }
            break;
        case WM_MOUSEMOVE: {
            int x = GET_X_LPARAM(lp), y = GET_Y_LPARAM(lp);
            if (!g.tracking) {
                TRACKMOUSEEVENT t{ sizeof(t), TME_LEAVE, hwnd, 0 };
                g.tracking = TrackMouseEvent(&t) != FALSE;
            }
            if (!g.dragPick.empty()) {
                PickDrag(g.dragPick, x, y);
                return 0;
            }
            if (g.dragThumb) {
                float s = Scale(), track = ClientH() - 12 * s;
                gfx::RectF th = Thumb();
                float room = track - th.h;
                float t = room > 0 ? (y - g.dragOffset - 6 * s) / room : 0;
                g.v.scrollY = g.scrollTarget = std::max(0.f, std::min(1.f, t)) * MaxScroll();
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            SetHover(TagAt(x, y));
            return 0;
        }
        case WM_MOUSELEAVE:
            g.tracking = false;
            if (!g.dragThumb) SetHover(L"");
            return 0;
        case WM_LBUTTONDOWN:
        case WM_LBUTTONDBLCLK: {
            int x = GET_X_LPARAM(lp), y = GET_Y_LPARAM(lp);
            g.keys.Mouse();
            if (GetFocus() != hwnd && GetFocus() != g.edit) SetFocus(hwnd);
            SetCapture(hwnd);
            std::wstring tag = TagAt(x, y);
            if (g.pick.open && tag == L"scroll") tag = L"pick:back";   // the page can't scroll under the sheet
            if (tag == L"pick:sv" || tag == L"pick:hue") {
                g.dragPick = tag;
                g.v.focused = tag;
                PickDrag(tag, x, y);
                return 0;
            }
            if (tag == L"scroll") {
                gfx::RectF th = Thumb();
                if (y >= th.y && y < th.B()) {
                    g.dragThumb = true;
                    g.dragOffset = y - th.y;
                } else {   // a click on the track pages toward it
                    g.scrollTarget += (y < th.y ? -1.f : 1.f) * ClientH() * 0.85f;
                    StartAnim();
                }
            } else {
                g.pressTag = tag;
                if (!tag.empty()) {
                    for (auto& h : g.hits)
                        if (h.tag == tag && h.focusable) g.v.focused = tag;
                }
            }
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        case WM_LBUTTONUP: {
            int x = GET_X_LPARAM(lp), y = GET_Y_LPARAM(lp);
            ReleaseCapture();
            if (!g.dragPick.empty()) {
                g.dragPick.clear();
                return 0;
            }
            if (g.dragThumb) {
                g.dragThumb = false;
                SetHover(TagAt(x, y));
                InvalidateRect(hwnd, nullptr, FALSE);   // the resting frame, drawn straight (ClearType text)
                return 0;
            }
            std::wstring tag = g.pressTag;
            g.pressTag.clear();
            InvalidateRect(hwnd, nullptr, FALSE);
            if (!tag.empty() && tag == TagAt(x, y)) Activate(tag);
            return 0;
        }
        case WM_CAPTURECHANGED:
            g.dragThumb = false;
            g.dragPick.clear();
            return 0;
        case WM_RBUTTONDOWN:
        case WM_MBUTTONDOWN:
        case WM_NCLBUTTONDOWN:
        case WM_NCRBUTTONDOWN:
            if (g.keys.on) {
                g.keys.Mouse();
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            break;
        case WM_MOUSEWHEEL: {
            int delta = GET_WHEEL_DELTA_WPARAM(wp);
            if (g.pick.open) return 0;
            if (GET_KEYSTATE_WPARAM(wp) & MK_CONTROL) {
                PanelAction(delta > 0 ? L"zoomstep:2" : L"zoomstep:0");
                return 0;
            }
            g.scrollTarget -= delta / 120.f * 72 * Scale();
            g.scrollTarget = std::max(0.f, std::min(g.scrollTarget, MaxScroll()));
            StartAnim();
            return 0;
        }
        case WM_SYSKEYDOWN:
            g.keys.Key((int)wp, true, false);
            break;
        case WM_KEYDOWN: {
            bool ctrl = GetKeyState(VK_CONTROL) < 0, shift = GetKeyState(VK_SHIFT) < 0;
            bool win = GetKeyState(VK_LWIN) < 0 || GetKeyState(VK_RWIN) < 0;
            bool was = g.keys.on;
            g.keys.Key((int)wp, false, win);
            float s = Scale();
            if (g.pick.open) {
                // arrows nudge the square (left/right = saturation, up/down = brightness) and the strip (hue)
                bool sv = g.v.focused == L"pick:sv", hue = g.v.focused == L"pick:hue";
                float step = shift ? 0.1f : 0.02f;
                if ((sv || hue) && wp >= VK_LEFT && wp <= VK_DOWN) {
                    if (sv && (wp == VK_LEFT || wp == VK_RIGHT)) g.pick.sat = std::max(0.f, std::min(1.f, g.pick.sat + (wp == VK_RIGHT ? step : -step)));
                    else if (sv) g.pick.val = std::max(0.f, std::min(1.f, g.pick.val + (wp == VK_UP ? step : -step)));
                    else g.pick.hue = std::fmod(g.pick.hue + (wp == VK_DOWN || wp == VK_RIGHT ? 1 : -1) * step * 180.f + 360.f, 360.f);
                    ShowHex();
                    InvalidateRect(hwnd, nullptr, FALSE);
                    return 0;
                }
                if (wp == VK_ESCAPE) {
                    PickDone(false);
                    return 0;
                }
                if (wp == VK_RETURN && (g.v.focused.empty() || g.v.focused == L"pick:sv" || g.v.focused == L"pick:hue")) {
                    PickDone(true);
                    return 0;
                }
                if (wp == VK_PRIOR || wp == VK_NEXT || wp == VK_HOME || wp == VK_END || ((wp == VK_OEM_PLUS || wp == VK_ADD || wp == VK_OEM_MINUS || wp == VK_SUBTRACT) && ctrl))
                    return 0;
            }
            switch (wp) {
                case VK_TAB: MoveFocus(shift ? -1 : 1); break;
                case VK_DOWN:
                    if (was && !g.v.focused.empty()) MoveFocus(1);
                    else g.scrollTarget += 60 * s;
                    break;
                case VK_UP:
                    if (was && !g.v.focused.empty()) MoveFocus(-1);
                    else g.scrollTarget -= 60 * s;
                    break;
                case VK_LEFT:
                case VK_RIGHT:
                    if (was && !g.v.focused.empty()) MoveInGroup(wp == VK_RIGHT ? 1 : -1);
                    break;
                case VK_RETURN:
                case VK_SPACE:
                    if (!g.v.focused.empty()) Activate(g.v.focused);
                    break;
                case VK_PRIOR: g.scrollTarget -= ClientH() * 0.85f; break;
                case VK_NEXT: g.scrollTarget += ClientH() * 0.85f; break;
                case VK_HOME: g.scrollTarget = 0; break;
                case VK_END: g.scrollTarget = MaxScroll(); break;
                case VK_ESCAPE:
                    if (!g.editing.empty()) EndEdit(false);
                    else PostMessageW(hwnd, WM_CLOSE, 0, 0);
                    break;
                case VK_OEM_PLUS:
                case VK_ADD:
                    if (ctrl) PanelAction(L"zoomstep:2");
                    break;
                case VK_OEM_MINUS:
                case VK_SUBTRACT:
                    if (ctrl) PanelAction(L"zoomstep:0");
                    break;
            }
            g.scrollTarget = std::max(0.f, std::min(g.scrollTarget, MaxScroll()));
            StartAnim();
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        case WM_COMMAND:
            if (HIWORD(wp) == EN_CHANGE && (HWND)lp == g.hexEdit && g.hexEdit) HexTyped();
            break;
        case WM_CTLCOLOREDIT:
            EnsureEditBrush();
            SetTextColor((HDC)wp, ToColorRef(AppLook().text));
            SetBkColor((HDC)wp, g.editBack);
            return (LRESULT)g.editBrush;
        case WM_TIMER:
            if (wp == kAnimTimer) {
                if (!StepAnim()) {
                    StopAnim();
                    SetTimer(hwnd, kWarmTimer, 250, nullptr);
                }
                // drawn now, not whenever Windows gets round to WM_PAINT (it waits until no other message is queued)
                InvalidateRect(hwnd, nullptr, FALSE);
                UpdateWindow(hwnd);
            } else if (wp == kWarmTimer) {
                KillTimer(hwnd, kWarmTimer);
                if (!g.animOn && g.cv.img) {
                    g.model.editing = g.editing;
                    g.model.pick = g.pick;
                    WarmPanelCache(ClientW(), ClientH(), g.model, AppLook(), Scale(), g.v);
                }
            }
            return 0;
        case WM_CLOSE:
            SaveBounds();
            DestroyWindow(hwnd);
            return 0;
        case WM_DESTROY:
            StopAnim();
            KillTimer(hwnd, kWarmTimer);
            DropPanelCache();
            g.edit = nullptr;   // destroyed with the window
            g.editing.clear();
            g.hexEdit = nullptr;
            g.pick = ColourPick();
            g.dragPick.clear();
            g.wnd = nullptr;
            g.cv.Free();
            if (g.editFont) DeleteObject(g.editFont);
            if (g.editBrush) DeleteObject(g.editBrush);
            g.editFont = nullptr;
            g.editBrush = nullptr;
            g.editFontPx = 0;
            g.v = PanelVisual();
            g.hits.clear();
            g.hoverTag.clear();
            g.pressTag.clear();
            g.keys = KeyMode();
            g.scrollTarget = 0;
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

}  // namespace

void PanelOpen(const std::wstring& renameKey) {
    HINSTANCE inst = GetModuleHandleW(nullptr);
    if (!g.wnd) {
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
            UINT dpiX = 96;
            using DpiFn = HRESULT(WINAPI*)(HMONITOR, int, UINT*, UINT*);
            if (HMODULE shcore = LoadLibraryW(L"shcore.dll")) {
                UINT dy = 96;
                if (auto fn = (DpiFn)GetProcAddress(shcore, "GetDpiForMonitor")) fn(mon, 0, &dpiX, &dy);
                FreeLibrary(shcore);
            }
            int workW = mi.rcWork.right - mi.rcWork.left, workH = mi.rcWork.bottom - mi.rcWork.top;
            int w = std::min(MulDiv(620, (int)dpiX, 96), workW * 9 / 10);
            int h = std::min(MulDiv(860, (int)dpiX, 96), workH * 9 / 10);
            r = { mi.rcWork.left + (workW - w) / 2, mi.rcWork.top + (workH - h) / 2, 0, 0 };
            r.right = r.left + w;
            r.bottom = r.top + h;
        }
        g.wnd = CreateWindowExW(0, kClass, L"Juice", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, r.left, r.top, r.right - r.left, r.bottom - r.top,
                                nullptr, nullptr, inst, nullptr);
        if (!g.wnd) return;
        g.model = BuildPanelModel();
        g.v.toggle.clear();
        g.frameStats = GetPrivateProfileIntW(L"Juice", L"FrameStats", 0, IniFile().c_str()) != 0;
        UpdateToggleTargets();
        ApplyFrame();   // before it shows: no white title bar first
        ShowWindow(g.wnd, SW_SHOWNORMAL);
    } else {
        if (IsIconic(g.wnd)) ShowWindow(g.wnd, SW_RESTORE);
        ShowWindow(g.wnd, SW_SHOW);
    }
    SetForegroundWindow(g.wnd);
    if (GetFocus() != g.edit) SetFocus(g.wnd);
    if (!renameKey.empty()) {
        PanelRefresh();
        UpdateWindow(g.wnd);
        for (auto& h : g.hits)
            if (h.tag == L"rename:" + renameKey) ScrollIntoView(h.r);
        g.v.scrollY = g.scrollTarget;   // jump: the field must land in place right away
        StartEdit(renameKey);
    }
}

void PanelRefresh() {
    if (!g.wnd) return;
    g.model = BuildPanelModel();
    g.v.modelGen++;
    if (!g.editing.empty()) {
        bool still = false;
        for (auto& d : g.model.devices) still |= d.key == g.editing;
        if (!still) EndEdit(false);
    }
    UpdateToggleTargets();
    InvalidateRect(g.wnd, nullptr, FALSE);
}

void PanelRetheme() {
    if (!g.wnd) return;
    ApplyFrame();
    EnsureEditBrush();
    for (HWND e : { g.edit, g.hexEdit })
        if (e) {
            EnsureEditFont(Scale());
            InvalidateRect(e, nullptr, TRUE);
        }
    PanelRefresh();
    // the title bar repaints with the new colours
    SetWindowPos(g.wnd, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
}

bool PanelIsOpen() { return g.wnd != nullptr; }

void PanelDestroy() {
    if (g.wnd) {
        SaveBounds();
        DestroyWindow(g.wnd);
    }
}
