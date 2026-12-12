// The right-click menu (tray icon and widget) in Juice's premium look: view.cpp lays it out and paints it,
// this file runs its windows. Each menu level is a layered, topmost tool window drawn for the monitor's
// scale; a short modal loop (like TrackPopupMenu's) runs until an item is picked or the menu is dismissed.
//
// Closing it is the part that has to be right:
//   - a press anywhere outside the menus closes them (a low-level mouse hook sees presses in other apps too),
//     and that press still reaches whatever was under it, like with Windows' own menus;
//   - Esc closes the innermost menu, Alt or the Windows key closes them all, switching apps closes them;
//   - an item acts on button-up only when its button went down on that same item after the menu showed.
//     Blend's menu vanished on the right-click that opened it because the opening click's own release was
//     taken as a choice / an outside click; here a release with no press inside the menu does nothing.
#include "common.h"

#include <algorithm>
#include <cmath>
#include <cwctype>

namespace {

const wchar_t kMenuClass[] = L"JuiceMenu";
enum : UINT_PTR { TIMER_OPEN = 1, TIMER_CLOSE = 2, TIMER_FADE = 3 };
const UINT kOpenDelay = 220, kCloseDelay = 320;   // hover time before a submenu opens / an abandoned one closes

struct Level {
    const std::vector<MenuItem>* items = nullptr;
    HWND hwnd = nullptr;
    Canvas32 cv;
    MenuLayout lay;
    float s = 1;
    int x = 0, y = 0;   // window position, screen pixels
    int hot = -1, open = -1;
    int down = -1;      // the row a mouse button went down on in this menu
    bool tracking = false;
    RECT Card() const {
        return { x + (int)lay.card.x, y + (int)lay.card.y, x + (int)lay.card.R(), y + (int)lay.card.B() };
    }
};

struct MenuRun {
    std::vector<std::unique_ptr<Level>> levels;
    HWND owner = nullptr;
    bool done = false;
    int result = 0;
    int fade = 255;
    HHOOK hook = nullptr;
};
MenuRun* g_run = nullptr;

float ScaleAt(POINT pt) {
    using DpiFn = HRESULT(WINAPI*)(HMONITOR, int, UINT*, UINT*);
    static DpiFn fn = [] {
        HMODULE m = LoadLibraryW(L"shcore.dll");
        return m ? (DpiFn)GetProcAddress(m, "GetDpiForMonitor") : nullptr;
    }();
    UINT dx = 0, dy = 0;
    HMONITOR mon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
    if (!fn || FAILED(fn(mon, 0 /* effective */, &dx, &dy)) || !dx) dx = GetDpiForSystem();
    return (dx ? dx : 96) / 96.f;
}

RECT WorkAt(POINT pt) {
    MONITORINFO mi{ sizeof(mi) };
    if (GetMonitorInfoW(MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST), &mi)) return mi.rcWork;
    RECT r;
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &r, 0);
    return r;
}

int LevelOf(HWND h) {
    if (!g_run || !h) return -1;
    for (size_t i = 0; i < g_run->levels.size(); i++)
        if (g_run->levels[i]->hwnd == h) return (int)i;
    return -1;
}

void Blend(Level& L, BYTE alpha) {
    SIZE sz{ L.cv.w, L.cv.h };
    POINT src{ 0, 0 };
    BLENDFUNCTION bf{ AC_SRC_OVER, 0, alpha, AC_SRC_ALPHA };
    UpdateLayeredWindow(L.hwnd, nullptr, nullptr, &sz, L.cv.dc, &src, 0, &bf, ULW_ALPHA);
}

void Repaint(Level& L) {
    if (!L.hwnd || !L.cv.Ensure(L.lay.w, L.lay.h)) return;
    PaintMenu(*L.cv.img, L.lay, *L.items, AppLook(), L.s, L.hot, L.open);
    GdiFlush();
    bool root = g_run && !g_run->levels.empty() && g_run->levels[0].get() == &L;
    Blend(L, root ? (BYTE)g_run->fade : 255);
}

void Wake() {
    if (g_run && !g_run->levels.empty() && IsWindow(g_run->levels[0]->hwnd)) PostMessageW(g_run->levels[0]->hwnd, WM_NULL, 0, 0);
}

void Finish(int id) {
    if (!g_run || g_run->done) return;
    g_run->result = id;
    g_run->done = true;
    Wake();
}
void Cancel() { Finish(0); }

// Closes the menus from level i inward.
void CloseFrom(size_t i) {
    if (!g_run) return;
    auto& lv = g_run->levels;
    while (lv.size() > i && lv.size() > 1) {
        HWND h = lv.back()->hwnd;
        lv.pop_back();
        if (IsWindow(h)) DestroyWindow(h);
    }
    if (i >= 1 && lv.size() == i) {
        Level& p = *lv[i - 1];
        KillTimer(p.hwnd, TIMER_CLOSE);
        if (p.open >= 0) {
            p.open = -1;
            Repaint(p);
        }
    }
}

// Makes a menu window for items: the root at the cursor, a submenu beside its parent's row.
bool OpenLevel(const std::vector<MenuItem>* items, int parent, int row, POINT cursor) {
    auto L = std::make_unique<Level>();
    L->items = items;
    POINT anchor = cursor;
    if (parent >= 0) {
        Level& P = *g_run->levels[parent];
        anchor = { P.x + (int)P.lay.card.R(), P.y + (int)P.lay.rows[row].y };
        L->s = P.s;
    } else {
        L->s = ScaleAt(cursor);
    }
    float s = L->s;
    L->lay = LayoutMenu(*items, s);
    int m = (int)L->lay.card.x, cw = (int)L->lay.card.w, ch = (int)L->lay.card.h;
    RECT work = WorkAt(anchor);
    int left, top;
    if (parent < 0) {
        // the card's corner at the pointer; flipped left / up when it would run off the screen (a tray menu
        // opens upward, sitting on the taskbar's edge)
        left = cursor.x;
        top = cursor.y;
        if (left + cw > work.right) left = cursor.x - cw;
        if (top + ch > work.bottom) top = std::min((int)cursor.y, (int)work.bottom) - ch;
    } else {
        Level& P = *g_run->levels[parent];
        int gap = (int)std::lround(2 * s);
        left = anchor.x + gap;
        top = anchor.y - (int)L->lay.rows[0].y + m;   // its first row level with the parent's row
        if (left + cw > work.right) left = P.x + (int)P.lay.card.x - gap - cw;   // no room on the right: the left side
    }
    left = std::max((int)work.left, std::min(left, (int)work.right - cw));
    top = std::max((int)work.top, std::min(top, (int)work.bottom - ch));
    L->x = left - m;
    L->y = top - m;
    HWND owner = parent < 0 ? g_run->owner : g_run->levels[0]->hwnd;
    DWORD ex = WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | (parent < 0 ? 0 : WS_EX_NOACTIVATE);
    L->hwnd = CreateWindowExW(ex, kMenuClass, L"Juice", WS_POPUP, L->x, L->y, L->lay.w, L->lay.h, owner, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (!L->hwnd) return false;
    Level& ref = *L;
    g_run->levels.push_back(std::move(L));
    Repaint(ref);
    if (parent < 0) {
        ShowWindow(ref.hwnd, SW_SHOW);
        SetForegroundWindow(ref.hwnd);   // so the keys come here, and switching apps closes it
    } else {
        ShowWindow(ref.hwnd, SW_SHOWNA);
    }
    return true;
}

int FirstSelectable(const std::vector<MenuItem>& items, int from, int step) {
    int n = (int)items.size();
    for (int k = 0; k < n; k++) {
        int i = ((from + step * k) % n + n) % n;
        if (items[i].Selectable()) return i;
    }
    return -1;
}

void OpenSub(size_t li, int row, bool keyboard) {
    if (!g_run || li >= g_run->levels.size()) return;
    Level& L = *g_run->levels[li];
    const MenuItem& it = (*L.items)[row];
    if (it.sub.empty() || !it.enabled) return;
    KillTimer(L.hwnd, TIMER_OPEN);
    KillTimer(L.hwnd, TIMER_CLOSE);
    if (L.open == row && g_run->levels.size() > li + 1) return;
    CloseFrom(li + 1);
    L.open = row;
    L.hot = row;
    Repaint(L);
    if (!OpenLevel(&it.sub, (int)li, row, POINT{}) ) return;
    if (keyboard) {
        Level& c = *g_run->levels.back();
        c.hot = FirstSelectable(*c.items, 0, 1);
        Repaint(c);
    }
}

void SetHot(size_t li, int it) {
    Level& L = *g_run->levels[li];
    if (it >= 0 && !(*L.items)[it].enabled) it = -1;
    if (it < 0 && L.open >= 0) it = L.open;   // the row whose submenu is showing stays lit
    if (it == L.open) KillTimer(L.hwnd, TIMER_CLOSE);
    if (it == L.hot) return;
    L.hot = it;
    Repaint(L);
    if (it >= 0 && !(*L.items)[it].sub.empty() && it != L.open) SetTimer(L.hwnd, TIMER_OPEN, kOpenDelay, nullptr);
    else KillTimer(L.hwnd, TIMER_OPEN);
    if (L.open >= 0 && it != L.open) SetTimer(L.hwnd, TIMER_CLOSE, kCloseDelay, nullptr);
}

void Activate(size_t li, int row, bool keyboard) {
    const MenuItem& it = (*g_run->levels[li]->items)[row];
    if (!it.Selectable()) return;
    if (!it.sub.empty()) OpenSub(li, row, keyboard);
    else Finish(it.id);
}

void Key(WPARAM vk) {
    auto& lv = g_run->levels;
    size_t li = lv.size() - 1;
    Level& D = *lv[li];
    const auto& items = *D.items;
    switch (vk) {
        case VK_ESCAPE:
            if (lv.size() > 1) CloseFrom(li);
            else Cancel();
            return;
        case VK_MENU:
        case VK_F10:
        case VK_LWIN:
        case VK_RWIN:
        case VK_APPS:
            Cancel();
            return;
        case VK_LEFT:
            if (lv.size() > 1) CloseFrom(li);
            return;
        case VK_RIGHT:
            if (D.hot >= 0 && !items[D.hot].sub.empty()) OpenSub(li, D.hot, true);
            return;
        case VK_UP:
        case VK_DOWN:
        case VK_HOME:
        case VK_END: {
            int n = (int)items.size();
            int next = vk == VK_HOME ? FirstSelectable(items, 0, 1)
                     : vk == VK_END  ? FirstSelectable(items, n - 1, -1)
                     : vk == VK_DOWN ? FirstSelectable(items, D.hot < 0 ? 0 : D.hot + 1, 1)
                                     : FirstSelectable(items, D.hot < 0 ? n - 1 : D.hot - 1, -1);
            KillTimer(D.hwnd, TIMER_OPEN);
            if (next >= 0 && next != D.hot) {
                D.hot = next;
                Repaint(D);
            }
            return;
        }
        case VK_RETURN:
        case VK_SPACE:
            if (D.hot >= 0) Activate(li, D.hot, true);
            return;
        default:
            break;
    }
    // A letter: the items that start with it; one of them acts at once, several take turns being lit.
    wchar_t ch = (wchar_t)MapVirtualKeyW((UINT)vk, MAPVK_VK_TO_CHAR);
    if (!iswalnum(ch)) return;
    std::vector<int> match;
    for (int i = 0; i < (int)items.size(); i++)
        if (items[i].Selectable() && !items[i].text.empty() && towlower(items[i].text[0]) == towlower(ch)) match.push_back(i);
    if (match.size() == 1) {
        D.hot = match[0];
        Repaint(D);
        Activate(li, match[0], true);
    } else if (!match.empty()) {
        auto at = std::upper_bound(match.begin(), match.end(), D.hot);
        D.hot = at == match.end() ? match[0] : *at;
        Repaint(D);
    }
}

LRESULT CALLBACK MouseHook(int code, WPARAM wp, LPARAM lp) {
    if (code == HC_ACTION && g_run && !g_run->done) {
        switch (wp) {
            case WM_LBUTTONDOWN:
            case WM_RBUTTONDOWN:
            case WM_MBUTTONDOWN:
            case WM_XBUTTONDOWN: {
                POINT pt = ((MSLLHOOKSTRUCT*)lp)->pt;
                bool inside = false;
                for (auto& L : g_run->levels) {
                    RECT r = L->Card();
                    if (PtInRect(&r, pt)) inside = true;
                }
                if (!inside) Cancel();   // the press itself still goes on to what is under it
                break;
            }
            default:
                break;
        }
    }
    return CallNextHookEx(nullptr, code, wp, lp);
}

LRESULT CALLBACK MenuProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    int li = LevelOf(hwnd);
    if (li < 0) return DefWindowProcW(hwnd, msg, wp, lp);
    Level& L = *g_run->levels[li];
    float x = (float)(short)LOWORD(lp), y = (float)(short)HIWORD(lp);
    switch (msg) {
        case WM_MOUSEACTIVATE:
            return MA_NOACTIVATE;
        case WM_MOUSEMOVE: {
            if (!L.tracking) {
                TRACKMOUSEEVENT t{ sizeof(t), TME_LEAVE, hwnd, 0 };
                L.tracking = TrackMouseEvent(&t) != FALSE;
            }
            if (li > 0) {   // inside a submenu: its parent keeps it open
                Level& P = *g_run->levels[li - 1];
                KillTimer(P.hwnd, TIMER_CLOSE);
                if (P.hot != P.open) {
                    P.hot = P.open;
                    Repaint(P);
                }
            }
            SetHot((size_t)li, MenuItemAt(L.lay, *L.items, x, y));
            return 0;
        }
        case WM_MOUSELEAVE:
            L.tracking = false;
            KillTimer(hwnd, TIMER_OPEN);
            if (L.hot != L.open) {
                L.hot = L.open;
                Repaint(L);
            }
            return 0;
        case WM_LBUTTONDOWN:
        case WM_RBUTTONDOWN: {
            int it = MenuItemAt(L.lay, *L.items, x, y);
            L.down = it;
            if (it >= 0 && !(*L.items)[it].sub.empty()) OpenSub((size_t)li, it, false);
            return 0;
        }
        case WM_LBUTTONUP:
        case WM_RBUTTONUP: {
            int it = MenuItemAt(L.lay, *L.items, x, y);
            int down = L.down;
            L.down = -1;
            if (it >= 0 && it == down && (*L.items)[it].sub.empty()) Activate((size_t)li, it, false);
            return 0;
        }
        case WM_TIMER:
            KillTimer(hwnd, wp);
            if (wp == TIMER_OPEN) {
                if (L.hot >= 0 && L.hot != L.open && !(*L.items)[L.hot].sub.empty()) OpenSub((size_t)li, L.hot, false);
            } else if (wp == TIMER_CLOSE) {
                if (L.open >= 0 && L.hot != L.open) {
                    CloseFrom((size_t)li + 1);
                    if (L.hot >= 0 && !(*L.items)[L.hot].sub.empty()) OpenSub((size_t)li, L.hot, false);
                }
            } else if (wp == TIMER_FADE && li == 0) {
                g_run->fade = std::min(255, g_run->fade + 42);
                Blend(L, (BYTE)g_run->fade);
                if (g_run->fade < 255) SetTimer(hwnd, TIMER_FADE, 15, nullptr);
            }
            return 0;
        case WM_ACTIVATE:
            if (li == 0 && LOWORD(wp) == WA_INACTIVE && LevelOf((HWND)lp) < 0) Cancel();
            return 0;
        case WM_CANCELMODE:
        case WM_DISPLAYCHANGE:
            Cancel();
            return 0;
        case WM_DESTROY:
            if (li == 0) Cancel();
            return 0;
        default:
            break;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

bool Register() {
    static bool ok = [] {
        WNDCLASSEXW wc{ sizeof(wc) };
        wc.lpfnWndProc = MenuProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpszClassName = kMenuClass;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        return RegisterClassExW(&wc) != 0;
    }();
    return ok;
}

}  // namespace

int RunMenu(HWND owner, const std::vector<MenuItem>& items) {
    if (g_run) return 0;   // one is showing already
    if (items.empty() || !Register()) return -1;
    MenuRun run;
    run.owner = owner;
    run.fade = AppSmooth() ? 90 : 255;
    g_run = &run;
    POINT pt;
    GetCursorPos(&pt);
    if (!OpenLevel(&items, -1, -1, pt)) {
        g_run = nullptr;
        return -1;   // the caller shows Windows' own menu instead
    }
    if (run.fade < 255) SetTimer(run.levels[0]->hwnd, TIMER_FADE, 15, nullptr);
    run.hook = SetWindowsHookExW(WH_MOUSE_LL, MouseHook, GetModuleHandleW(nullptr), 0);
    MSG msg;
    while (!run.done) {
        BOOL r = GetMessageW(&msg, nullptr, 0, 0);
        if (r == 0) {
            PostQuitMessage((int)msg.wParam);   // Juice is closing: hand the quit back to the main loop
            break;
        }
        if (r < 0) break;
        // While the menu is up every key is the menu's (like Windows' own menus).
        if (msg.message == WM_KEYDOWN || msg.message == WM_SYSKEYDOWN) {
            Key(msg.wParam);
            continue;
        }
        if (msg.message >= WM_KEYFIRST && msg.message <= WM_KEYLAST) continue;
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    if (run.hook) UnhookWindowsHookEx(run.hook);
    int result = run.result;
    std::vector<HWND> wins;
    for (auto& L : run.levels) wins.push_back(L->hwnd);
    run.done = true;
    g_run = nullptr;
    for (auto it = wins.rbegin(); it != wins.rend(); ++it)
        if (IsWindow(*it)) DestroyWindow(*it);
    return result;
}
