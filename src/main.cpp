// Juice: tray icons with the battery % of each device, a desktop widget, low-battery alerts.
#include "common.h"
#include "gesture.h"

#include <dbt.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>

#include <algorithm>
#include <cmath>
#include <cwchar>
#include <map>
#include <set>
#include <vector>

namespace {

// ---- constants ----------------------------------------------------------------------------------

const wchar_t kAppName[] = L"Juice";
#ifdef JUICE_DEV   // test builds run beside the real Juice: own mutex and message window, never the Run key
const wchar_t kMsgClass[] = L"JuiceMsgWindowDev";
#else
const wchar_t kMsgClass[] = L"JuiceMsgWindow";
#endif
#ifdef JUICE_DEV
const wchar_t kWidgetClass[] = L"JuiceWidgetDev";
#else
const wchar_t kWidgetClass[] = L"JuiceWidget";
#endif
#ifdef JUICE_DEV
const wchar_t kMutexName[] = L"Local\\JuiceBatteryTray-Anas-Dev";
#else
const wchar_t kMutexName[] = L"Local\\JuiceBatteryTray-Anas";
#endif
const wchar_t kRunKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
const wchar_t kApprovedKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\StartupApproved\\Run";

enum : UINT {
    WM_APP_TRAY = WM_APP + 1,
    WM_APP_POLL = WM_APP + 2,
    WM_APP_SHOW = WM_APP + 3,
    WM_APP_EXIT = WM_APP + 4,   // "Juice.exe --exit" (Minibar's Stop / updates): close cleanly
};
enum : UINT_PTR {
    TIMER_HOUSEKEEPING = 1,  // every 20 s: pending alerts, stale devices, watchdog
    TIMER_DEVCHANGE = 2,
    TIMER_RESUME = 3,
    TIMER_PROMOTE = 4,
    TIMER_SAVEPOS = 5,   // (unused now)
    TIMER_EASE = 6,          // the widget's bars glide to a new level (Smooth on)
    TIMER_WFX = 7,           // the widget's hover and press fade (runs only while it moves)
};
enum : UINT {
    IDM_OPEN = 100,
    IDM_WIDGET,
    IDM_ONTOP,
    IDM_REFRESH,
    IDM_DIAG,
    IDM_EXIT,
    IDM_DEVICE = 1000,    // 1000 + 3 x device: hide / show, rename, original name
};
const UINT kPlaceholderIcon = 1;

// ---- settings -----------------------------------------------------------------------------------

std::wstring IniPath() { return DataDir() + L"\\settings.ini"; }
int GetInt(const wchar_t* key, int def) { return (int)GetPrivateProfileIntW(kAppName, key, def, IniPath().c_str()); }
void SetInt(const wchar_t* key, int v) { WritePrivateProfileStringW(kAppName, key, std::to_wstring(v).c_str(), IniPath().c_str()); }

struct Settings {
    int alertAt = 20;  // 0 = off
    bool widget = true;
    bool onTop = false;
    int wx = INT_MIN, wy = INT_MIN;
    bool autostart = true;
    int iconStyle = 0;  // 0 = device symbol + ring, 1 = number
    bool showNames = false;  // device names in the widget
    ThemeMode theme = ThemeMode::Oled;  // Theme=dark | oled (Minibar's light falls back to dark)
    gfx::ARGB accent = kDefaultAccent;  // Accent=#RRGGBB (Minibar's Apply to all writes it too)
    int zoom = 100;                     // Zoom=80..200: the widget and the Settings window
    bool smooth = true;                 // Smooth=1: bars and switches glide
    bool reduced = false;               // ReducedEffects=1: no corner light, halos or glows
    int widgetStyle = 0;                // WidgetStyle=0 pill, 1 compact, 2 full
    void LoadLook() {
        // Only these two come from Minibar's "Apply to all apps"; the rest of the file stays as Juice holds it.
        wchar_t th[16] = {};
        GetPrivateProfileStringW(kAppName, L"Theme", L"oled", th, 16, IniPath().c_str());
        theme = ParseTheme(th);
        wchar_t ac[32] = {};
        GetPrivateProfileStringW(kAppName, L"Accent", L"", ac, 32, IniPath().c_str());
        accent = kDefaultAccent;
        ParseAccent(ac, accent);   // empty or junk: the kit's gold
    }
    void Load() {
        // Hand-edited or damaged values fall back to the default instead of changing behaviour.
        wchar_t raw[32] = {};
        GetPrivateProfileStringW(kAppName, L"AlertAt", L"20", raw, 32, IniPath().c_str());
        wchar_t* end = nullptr;
        long parsed = wcstol(raw, &end, 10);
        bool valid = end != raw && *end == 0 &&
                     (parsed == 0 || parsed == 10 || parsed == 15 || parsed == 20 || parsed == 25 || parsed == 30);
        alertAt = valid ? (int)parsed : 20;
        widget = GetInt(L"Widget", 1) != 0;
        onTop = GetInt(L"WidgetOnTop", 0) != 0;
        wx = GetInt(L"WidgetX", INT_MIN);
        wy = GetInt(L"WidgetY", INT_MIN);
        autostart = GetInt(L"Autostart", 1) != 0;
        showNames = GetInt(L"WidgetNames", 0) != 0;
        iconStyle = GetInt(L"IconStyle", 0) == 1 ? 1 : 0;
        LoadLook();
        wchar_t zm[16] = {};
        GetPrivateProfileStringW(kAppName, L"Zoom", L"100", zm, 16, IniPath().c_str());
        zoom = ParseZoom(zm);
        BOOL anim = TRUE;
        SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &anim, 0);   // Windows animations off: start calm
        smooth = GetInt(L"Smooth", anim ? 1 : 0) != 0;
        reduced = GetInt(L"ReducedEffects", 0) != 0;
        widgetStyle = std::max(0, std::min(2, GetInt(L"WidgetStyle", 0)));
    }
} g_set;

void SaveTheme() { WritePrivateProfileStringW(kAppName, L"Theme", ThemeName(g_set.theme), IniPath().c_str()); }
void SaveAccent() { WritePrivateProfileStringW(kAppName, L"Accent", AccentHex(g_set.accent).c_str(), IniPath().c_str()); }

Look g_look;
void RebuildLook() { g_look = MakeLook(g_set.theme, g_set.accent); }

// ---- state --------------------------------------------------------------------------------------

struct Entry {
    Reading r;
    ULONGLONG lastSeen = 0;
    bool stale = false;
    bool iconAdded = false;
    UINT iconId = 0;
    HICON icon = nullptr;
    std::wstring iconSig, tipSig;
    bool alertPending = false;
};

HINSTANCE g_inst;
HWND g_msgWnd = nullptr, g_widget = nullptr;
UINT g_taskbarCreated = 0;
UINT g_minibarTheme = 0;   // "Minibar.Theme.v1": Minibar's Apply to all apps changed Theme / Accent
std::map<std::wstring, Entry> g_devs;
std::set<std::wstring> g_alerted;  // devices already warned about; survives them dropping off the list
bool g_exiting = false;
bool g_placeholder = false;
HICON g_placeholderIcon = nullptr;
bool g_firstRun = false;
ULONGLONG g_startTick = 0;  // AwakeMs()
ULONGLONG g_resumeAt = 0;   // AwakeMs() of the last wake from sleep

// ---- helpers ------------------------------------------------------------------------------------

// Saved per device in settings.ini: [Names] key=custom name, [Hidden] key=name shown in the menu.
// INI files here are ANSI, so anything else (Arabic names, for example) is stored as \uXXXX.
std::map<std::wstring, std::wstring> g_names, g_hidden;

std::wstring EscapeIni(const std::wstring& s) {
    std::wstring o;
    for (wchar_t c : s) {
        if (c >= 0x20 && c < 0x7F && c != L'\\' && c != L'"' && c != L'\'' && c != L';') o += c;
        else o += Fmt(L"\\u%04X", (unsigned)c);
    }
    return o;
}

std::wstring UnescapeIni(const std::wstring& s) {
    std::wstring o;
    for (size_t i = 0; i < s.size(); i++) {
        if (s[i] == L'\\' && i + 5 < s.size() && s[i + 1] == L'u') {
            wchar_t hex[5] = { s[i + 2], s[i + 3], s[i + 4], s[i + 5], 0 };
            wchar_t* end = nullptr;
            unsigned long v = wcstoul(hex, &end, 16);
            if (end == hex + 4) {
                o += (wchar_t)v;
                i += 5;
                continue;
            }
        }
        o += s[i];
    }
    return o;
}

std::map<std::wstring, std::wstring> LoadSection(const wchar_t* section) {
    std::map<std::wstring, std::wstring> out;
    std::vector<wchar_t> buf(32767);
    DWORD n = GetPrivateProfileSectionW(section, buf.data(), (DWORD)buf.size(), IniPath().c_str());
    for (DWORD i = 0; i < n && buf[i];) {
        std::wstring line = buf.data() + i;
        i += (DWORD)line.size() + 1;
        size_t eq = line.find(L'=');
        if (eq != std::wstring::npos && eq > 0) out[line.substr(0, eq)] = UnescapeIni(line.substr(eq + 1));
    }
    return out;
}

void SaveEntry(const wchar_t* section, const std::wstring& key, const std::wstring* value) {
    WritePrivateProfileStringW(section, key.c_str(), value ? EscapeIni(*value).c_str() : nullptr, IniPath().c_str());
}

std::wstring DisplayName(const Entry& e) {
    auto it = g_names.find(e.r.key);
    return it != g_names.end() ? it->second : e.r.name;
}

bool IsHidden(const std::wstring& key) { return g_hidden.count(key) != 0; }

const wchar_t* GenericName(Kind k) {
    switch (k) {
        case Kind::Mouse: return L"Wireless mouse";
        case Kind::Keyboard: return L"Wireless keyboard";
        case Kind::Gamepad: return L"Controller";
        case Kind::Earbuds: return L"Earbuds";
        case Kind::Headphones: return L"Headphones";
        case Kind::Headset: return L"Headset";
        default: return L"Wireless device";
    }
}

UINT IconIdFor(const std::wstring& key) {
    // Stable across runs, so Windows remembers per icon whether it is shown on the taskbar.
    UINT h = 2166136261u;
    for (wchar_t c : key) {
        h ^= (UINT)c;
        h *= 16777619u;
    }
    return 1000 + h % 60000;
}

int KindOrder(Kind k) {
    switch (k) {
        case Kind::Earbuds: return 0;
        case Kind::Headphones: return 1;
        case Kind::Headset: return 2;
        case Kind::Mouse: return 3;
        case Kind::Keyboard: return 4;
        case Kind::Gamepad: return 5;
        default: return 6;
    }
}

// Every device Juice knows, including hidden ones that are switched off right now, in the order Anas arranged
// (Devices page). Devices without a saved place come after, by kind and name.
struct KnownDevice {
    std::wstring key, label;
    Kind kind = Kind::Other;
    bool hidden = false, present = false;
};

std::vector<std::wstring> g_order;   // [Order] in settings.ini: key=position

int OrderRank(const std::wstring& key) {
    auto it = std::find(g_order.begin(), g_order.end(), key);
    return it == g_order.end() ? INT_MAX : (int)(it - g_order.begin());
}

std::vector<KnownDevice> KnownDevices() {
    std::vector<KnownDevice> v;
    for (auto& [k, e] : g_devs) v.push_back({ k, DisplayName(e), e.r.kind, IsHidden(k), true });
    for (auto& [k, label] : g_hidden)
        if (!g_devs.count(k)) {
            auto n = g_names.find(k);
            v.push_back({ k, n != g_names.end() ? n->second : label, Kind::Other, true, false });
        }
    std::sort(v.begin(), v.end(), [](const KnownDevice& a, const KnownDevice& b) {
        int ra = OrderRank(a.key), rb = OrderRank(b.key);
        if (ra != rb) return ra < rb;
        if (KindOrder(a.kind) != KindOrder(b.kind)) return KindOrder(a.kind) < KindOrder(b.kind);
        return a.label < b.label;
    });
    return v;
}

std::vector<Entry*> Ordered() {
    std::vector<Entry*> v;
    for (const KnownDevice& k : KnownDevices())
        if (k.present && !k.hidden) v.push_back(&g_devs[k.key]);
    return v;
}

void LoadOrder() {
    auto sec = LoadSection(L"Order");
    std::vector<std::pair<int, std::wstring>> v;
    for (auto& [k, val] : sec) v.push_back({ _wtoi(val.c_str()), k });
    std::sort(v.begin(), v.end());
    g_order.clear();
    for (auto& p : v) g_order.push_back(p.second);
}

void SaveOrder() {
    WritePrivateProfileStringW(L"Order", nullptr, nullptr, IniPath().c_str());   // the whole section goes
    for (size_t i = 0; i < g_order.size(); i++) {
        std::wstring n = std::to_wstring(i);
        SaveEntry(L"Order", g_order[i], &n);
    }
}

// Puts `key` at `to` (0-based) in the full list and keeps places of devices that are away right now.
void MoveDevice(const std::wstring& key, int to) {
    std::vector<std::wstring> keys;
    for (const KnownDevice& k : KnownDevices()) keys.push_back(k.key);
    auto it = std::find(keys.begin(), keys.end(), key);
    if (it == keys.end()) return;
    keys.erase(it);
    to = std::max(0, std::min((int)keys.size(), to));
    keys.insert(keys.begin() + to, key);
    for (auto& k : g_order)
        if (std::find(keys.begin(), keys.end(), k) == keys.end()) keys.push_back(k);
    g_order = keys;
    SaveOrder();
}

bool LightTaskbar() {
    DWORD v = 0, sz = sizeof(v);
    if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", L"SystemUsesLightTheme",
                     RRF_RT_REG_DWORD, nullptr, &v, &sz) != ERROR_SUCCESS)
        return false;
    return v != 0;
}

Tone ToneFor(const Entry& e) {
    if (e.stale) return Tone::Stale;
    if (e.r.charging) return Tone::Charging;
    int t = g_set.alertAt > 0 ? g_set.alertAt : 20;
    if (e.r.percent >= 0 && e.r.percent <= t) return Tone::Low;
    if (e.r.percent >= 0 && e.r.percent <= t + 15) return Tone::Warn;
    return Tone::Normal;
}

// Tray colours follow the taskbar (light or dark), not Juice's own theme.
COLORREF TrayColor(Tone t, bool light) {
    switch (t) {
        case Tone::Low: return light ? RGB(0xC4, 0x2B, 0x1C) : RGB(0xFF, 0x63, 0x5A);
        case Tone::Warn: return light ? RGB(0xB3, 0x6B, 0x00) : RGB(0xFF, 0xC1, 0x3B);
        case Tone::Charging: return light ? RGB(0x0F, 0x7B, 0x0F) : RGB(0x6C, 0xD8, 0x6C);
        case Tone::Stale: return light ? RGB(0x8A, 0x8A, 0x8A) : RGB(0x8C, 0x8C, 0x8C);
        default: return light ? RGB(0x1A, 0x1A, 0x1A) : RGB(0xFF, 0xFF, 0xFF);
    }
}

std::wstring PctText(int v) { return v < 0 ? L"?" : std::to_wstring(v) + L"%"; }

// ---- tray icon drawing (icons.cpp) ----------------------------------------------------------------

int TrayIconSize() {
    // The current scale, so icons stay sharp after a display scale change without a restart.
    UINT dpi = g_msgWnd ? GetDpiForWindow(g_msgWnd) : 0;
    int s = dpi ? GetSystemMetricsForDpi(SM_CXSMICON, dpi) : GetSystemMetrics(SM_CXSMICON);
    return s > 0 ? s : 16;
}

// ---- tray icons -----------------------------------------------------------------------------------

std::wstring TipFor(const Entry& e) {
    std::wstring t = DisplayName(e) + L"\n";
    if (e.r.buds) {
        t += L"L " + PctText(e.r.left) + (e.r.leftChg ? L"\x26A1" : L"") + L"   R " + PctText(e.r.right) + (e.r.rightChg ? L"\x26A1" : L"") +
             L"   Case " + PctText(e.r.box) + (e.r.boxChg ? L"\x26A1" : L"");
    } else {
        t += PctText(e.r.percent);
        if (e.r.charging) t += L" \x26A1 charging";
    }
    if (e.stale) {
        ULONGLONG mins = (AwakeMs() - e.lastSeen) / 60000;
        t += mins ? Fmt(L"\n(asleep, last seen %llu min ago)", mins) : std::wstring(L"\n(asleep)");
    }
    if (t.size() > 127) t.resize(127);
    return t;
}

void FillNid(NOTIFYICONDATAW& nid, UINT id) {
    nid = {};
    nid.cbSize = sizeof(nid);
    nid.hWnd = g_msgWnd;
    nid.uID = id;
}

bool AddIcon(UINT id, HICON icon, const std::wstring& tip) {
    NOTIFYICONDATAW nid;
    FillNid(nid, id);
    nid.uFlags = NIF_ICON | NIF_TIP | NIF_MESSAGE | NIF_SHOWTIP;
    nid.uCallbackMessage = WM_APP_TRAY;
    nid.hIcon = icon;
    wcsncpy(nid.szTip, tip.c_str(), 127);
    if (!Shell_NotifyIconW(NIM_ADD, &nid)) {
        // Already there (e.g. after an Explorer hiccup): update it instead.
        if (!Shell_NotifyIconW(NIM_MODIFY, &nid)) return false;
    }
    nid.uVersion = NOTIFYICON_VERSION_4;
    Shell_NotifyIconW(NIM_SETVERSION, &nid);
    return true;
}

void ModifyIcon(UINT id, HICON icon, const std::wstring& tip) {
    NOTIFYICONDATAW nid;
    FillNid(nid, id);
    nid.uFlags = NIF_ICON | NIF_TIP | NIF_SHOWTIP;
    nid.hIcon = icon;
    wcsncpy(nid.szTip, tip.c_str(), 127);
    Shell_NotifyIconW(NIM_MODIFY, &nid);
}

void DeleteIcon(UINT id) {
    NOTIFYICONDATAW nid;
    FillNid(nid, id);
    Shell_NotifyIconW(NIM_DELETE, &nid);
}

void RefreshIcons(bool force) {
    bool light = LightTaskbar();
    int size = TrayIconSize();
    for (auto& [k, e] : g_devs)
        if (e.iconAdded && IsHidden(k)) {
            DeleteIcon(e.iconId);
            e.iconAdded = false;
        }
    auto list = Ordered();
    bool anyAdded = false;
    for (Entry* e : list) {
        std::wstring text = e->r.percent >= 0 ? std::to_wstring(e->r.percent) : L"?";
        Tone tone = ToneFor(*e);
        COLORREF col = TrayColor(tone, light);
        // Symbol style: the symbol in the taskbar's text colour (grey when asleep), the ring
        // filled in the level's colour (white normally, amber / red when low, green charging).
        COLORREF fg = e->stale ? TrayColor(Tone::Stale, light) : TrayColor(Tone::Normal, light);
        std::wstring sig = text + Fmt(L"|%06X|%d|%d|%d|%d", (unsigned)col, size, g_set.iconStyle, (int)e->r.kind, e->stale);
        std::wstring tip = TipFor(*e);
        if (!force && e->iconAdded && sig == e->iconSig && tip == e->tipSig) continue;
        if (sig != e->iconSig || !e->icon || force) {
            HICON fresh = g_set.iconStyle == 1 ? MakeNumberIcon(text, col, size) : MakeDeviceIcon(e->r.kind, e->r.percent, fg, col, size);
            if (fresh) {
                if (e->icon) DestroyIcon(e->icon);
                e->icon = fresh;
                e->iconSig = sig;
            }
        }
        e->tipSig = tip;
        e->iconId = IconIdFor(e->r.key);
        if (!e->iconAdded || force) {
            e->iconAdded = AddIcon(e->iconId, e->icon, tip);
            anyAdded |= e->iconAdded;
        } else {
            ModifyIcon(e->iconId, e->icon, tip);
        }
    }
    // A grey dash while no device is found, so the menu stays reachable.
    bool wantPlaceholder = list.empty();
    if (wantPlaceholder && (!g_placeholder || force)) {
        if (g_placeholderIcon) DestroyIcon(g_placeholderIcon);
        g_placeholderIcon = MakeNumberIcon(L"\x2013", TrayColor(Tone::Stale, light), size);
        g_placeholder = AddIcon(kPlaceholderIcon, g_placeholderIcon, g_devs.empty() ? L"Juice\nLooking for your devices..." : L"Juice\nAll devices are hidden");
        anyAdded |= g_placeholder;
    } else if (!wantPlaceholder && g_placeholder) {
        DeleteIcon(kPlaceholderIcon);
        g_placeholder = false;
    }
    if (anyAdded) SetTimer(g_msgWnd, TIMER_PROMOTE, 3000, nullptr);
}

// Explorer stores paths under a known folder as "{folder GUID}\\rest", e.g. Documents.
std::wstring ExpandKnownFolder(const std::wstring& p) {
    if (p.size() < 39 || p[0] != L'{' || p[37] != L'}') return p;
    GUID g;
    if (FAILED(CLSIDFromString(p.substr(0, 38).c_str(), &g))) return p;
    wchar_t* base = nullptr;
    if (FAILED(SHGetKnownFolderPath(g, 0, nullptr, &base)) || !base) return p;
    std::wstring out = std::wstring(base) + p.substr(38);
    CoTaskMemFree(base);
    return out;
}

// Windows 11 puts new tray icons in the overflow menu. Show ours on the taskbar the first time
// each one appears; if Anas hides one later, Windows records that and it is left alone.
void PromoteIcons() {
    HKEY root;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Control Panel\\NotifyIconSettings", 0, KEY_READ, &root) != ERROR_SUCCESS) return;
    std::wstring exe = ExePath();
    for (DWORD i = 0;; i++) {
        wchar_t sub[128];
        DWORD len = 128;
        if (RegEnumKeyExW(root, i, sub, &len, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS) break;
        HKEY k;
        if (RegOpenKeyExW(root, sub, 0, KEY_READ | KEY_SET_VALUE, &k) != ERROR_SUCCESS) continue;
        wchar_t path[MAX_PATH * 2] = {};
        DWORD sz = sizeof(path) - sizeof(wchar_t);
        DWORD type = 0;
        if (RegQueryValueExW(k, L"ExecutablePath", nullptr, &type, (BYTE*)path, &sz) == ERROR_SUCCESS && type == REG_SZ &&
            _wcsicmp(ExpandKnownFolder(path).c_str(), exe.c_str()) == 0) {
            DWORD v = 0, vsz = sizeof(v);
            if (RegQueryValueExW(k, L"IsPromoted", nullptr, nullptr, (BYTE*)&v, &vsz) != ERROR_SUCCESS) {
                DWORD one = 1;
                RegSetValueExW(k, L"IsPromoted", 0, REG_DWORD, (const BYTE*)&one, sizeof(one));
            }
        }
        RegCloseKey(k);
    }
    RegCloseKey(root);
}

// ---- alerts ---------------------------------------------------------------------------------------

bool UserBusy() {
    QUERY_USER_NOTIFICATION_STATE s;
    if (FAILED(SHQueryUserNotificationState(&s))) return false;
    // Locked / screen off and quiet hours count too: hold the alert until it can actually be seen.
    return s == QUNS_BUSY || s == QUNS_RUNNING_D3D_FULL_SCREEN || s == QUNS_PRESENTATION_MODE || s == QUNS_NOT_PRESENT ||
           s == QUNS_QUIET_TIME;
}

bool ShowAlert(Entry& e) {
    NOTIFYICONDATAW nid;
    FillNid(nid, e.iconId);
    nid.uFlags = NIF_INFO;
    nid.dwInfoFlags = NIIF_WARNING | NIIF_LARGE_ICON;
    std::wstring title = DisplayName(e) + L" is low";
    std::wstring body = e.r.buds ? (L"L " + PctText(e.r.left) + L"  R " + PctText(e.r.right) + L"  Case " + PctText(e.r.box))
                                 : (PctText(e.r.percent) + L" left. Time to charge.");
    wcsncpy(nid.szInfoTitle, title.c_str(), 63);
    wcsncpy(nid.szInfo, body.c_str(), 255);
    if (!Shell_NotifyIconW(NIM_MODIFY, &nid)) return false;  // e.g. Explorer restarting: retried shortly
    Log(L"alert: %ls %d%%", e.r.name.c_str(), e.r.percent);
    return true;
}

void CheckAlerts() {
    if (g_set.alertAt <= 0) return;
    for (auto& [k, e] : g_devs) {
        int pct = e.r.percent;
        if (e.r.charging || pct >= g_set.alertAt + 5) {
            g_alerted.erase(k);  // charged again: the next low level gets a new alert
            e.alertPending = false;
            continue;
        }
        if (IsHidden(k) || e.stale || e.r.noAlert || pct < 0 || pct > g_set.alertAt || g_alerted.count(k) || !e.iconAdded) continue;
        if (UserBusy()) {
            e.alertPending = true;  // gaming / full screen / locked: tell later
            continue;
        }
        if (ShowAlert(e)) {
            g_alerted.insert(k);
            e.alertPending = false;
        } else {
            e.alertPending = true;
        }
    }
}

// ---- autostart ------------------------------------------------------------------------------------

bool AutostartActive() {
    wchar_t buf[MAX_PATH * 2] = {};
    DWORD sz = sizeof(buf);
    if (RegGetValueW(HKEY_CURRENT_USER, kRunKey, kAppName, RRF_RT_REG_SZ, nullptr, buf, &sz) != ERROR_SUCCESS) return false;
    BYTE approved[12] = {};
    DWORD asz = sizeof(approved);
    if (RegGetValueW(HKEY_CURRENT_USER, kApprovedKey, kAppName, RRF_RT_REG_BINARY, nullptr, approved, &asz) == ERROR_SUCCESS && asz >= 1 &&
        (approved[0] & 1))
        return false;  // switched off in Task Manager > Startup apps
    return true;
}

void SetAutostart(bool on) {
    HKEY k;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, kRunKey, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &k, nullptr) != ERROR_SUCCESS) return;
    if (on) {
        std::wstring v = L"\"" + ExePath() + L"\" --autostart";
        RegSetValueExW(k, kAppName, 0, REG_SZ, (const BYTE*)v.c_str(), (DWORD)((v.size() + 1) * sizeof(wchar_t)));
    } else {
        RegDeleteValueW(k, kAppName);
    }
    RegCloseKey(k);
    if (on) {
        // Re-enable if it was switched off in Task Manager.
        HKEY a;
        if (RegOpenKeyExW(HKEY_CURRENT_USER, kApprovedKey, 0, KEY_SET_VALUE, &a) == ERROR_SUCCESS) {
            RegDeleteValueW(a, kAppName);
            RegCloseKey(a);
        }
    }
}

// ---- restart after a crash / hang -----------------------------------------------------------------

bool MayRestart() {
    // At most 3 automatic restarts per 10 minutes, so a broken setup cannot loop forever.
    FILETIME ft;
    GetSystemTimeAsFileTime(&ft);
    long long now = (long long)((((ULONGLONG)ft.dwHighDateTime << 32) | ft.dwLowDateTime) / 10000000ULL);
    wchar_t buf[256] = {};
    GetPrivateProfileStringW(kAppName, L"Restarts", L"", buf, 256, IniPath().c_str());
    std::vector<long long> times;
    for (wchar_t* p = buf; *p;) {
        wchar_t* end;
        long long v = wcstoll(p, &end, 10);
        if (end == p) break;
        if (now - v < 600) times.push_back(v);
        p = *end ? end + 1 : end;
    }
    if (times.size() >= 3) return false;
    times.push_back(now);
    std::wstring s;
    for (auto t : times) s += std::to_wstring(t) + L",";
    WritePrivateProfileStringW(kAppName, L"Restarts", s.c_str(), IniPath().c_str());
    return true;
}

void RelaunchSelf() {
    if (!MayRestart()) {
        Log(L"not restarting: too many restarts in 10 minutes");
        return;
    }
    std::wstring cmd = L"\"" + ExePath() + L"\" --restarted";
    STARTUPINFOW si{ sizeof(si) };
    PROCESS_INFORMATION pi{};
    if (CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }
}

LONG WINAPI CrashFilter(EXCEPTION_POINTERS* ep) {
    Log(L"crash: exception %08lX at %p - restarting", ep && ep->ExceptionRecord ? ep->ExceptionRecord->ExceptionCode : 0,
        ep && ep->ExceptionRecord ? ep->ExceptionRecord->ExceptionAddress : nullptr);
    for (auto& [k, e] : g_devs)
        if (e.iconAdded) DeleteIcon(e.iconId);
    if (g_placeholder) DeleteIcon(kPlaceholderIcon);
    if (!g_exiting) RelaunchSelf();  // a problem while closing must not bring Juice back
    return EXCEPTION_EXECUTE_HANDLER;
}

// ---- widget ---------------------------------------------------------------------------------------
// A layered window drawn with per-pixel alpha (view.cpp's PaintWidget): rounded glass, the accent glow and
// a tile per device. It is drawn for the scale of the monitor it is on, so it stays sharp when dragged
// between screens with different scaling.

Canvas32 g_wcv;
std::map<std::wstring, float> g_shown;   // the level each bar shows while it glides (Smooth on)
Gesture g_gest;
POINT g_dragFrom{};                      // the widget's top-left when the press began
bool g_wTrack = false, g_wOver = false;
WidgetFx g_wfx;                          // what the mouse is doing to the widget now (animated)

float ScaleFor(HWND w) {
    int dpi = w ? (int)GetDpiForWindow(w) : 96;
    if (dpi <= 0) dpi = 96;
    return dpi / 96.f * g_set.zoom / 100.f;
}

int Sc(int v, int dpi) { return MulDiv(v, dpi, 96); }

std::wstring SeenText(const Entry& e) {
    if (!e.stale || !e.lastSeen) return L"";
    ULONGLONG mins = (AwakeMs() - e.lastSeen) / 60000;
    return mins ? Fmt(L"last seen %llu min ago", mins) : std::wstring();
}

DevRow RowFor(const Entry& e) {
    DevRow d;
    d.key = e.r.key;
    d.name = DisplayName(e);
    d.original = e.r.name;
    d.renamed = g_names.count(e.r.key) != 0 && d.name != e.r.name;
    d.via = e.r.via;
    d.kind = e.r.kind;
    d.percent = e.r.percent;
    d.charging = e.r.charging;
    d.stale = e.stale;
    d.buds = e.r.buds;
    d.left = e.r.left;
    d.right = e.r.right;
    d.box = e.r.box;
    d.leftChg = e.r.leftChg;
    d.rightChg = e.r.rightChg;
    d.boxChg = e.r.boxChg;
    d.hidden = IsHidden(e.r.key);
    d.present = true;
    d.tone = ToneFor(e);
    d.seen = SeenText(e);
    return d;
}

WidgetModel BuildWidgetModel() {
    WidgetModel m;
    m.showNames = g_set.showNames;
    m.anyKnown = !g_devs.empty();
    m.style = ParseWidgetStyle(g_set.widgetStyle);
    for (Entry* e : Ordered()) {
        DevRow d = RowFor(*e);
        if (g_set.smooth) {
            auto it = g_shown.find(d.key);
            if (it != g_shown.end()) d.shown = it->second;
        }
        m.rows.push_back(d);
    }
    return m;
}

// One step of the glide toward each device's level. True while something still moves.
bool StepEase() {
    bool moving = false;
    for (Entry* e : Ordered()) {
        float target = (float)std::max(0, e->r.percent);
        auto it = g_shown.find(e->r.key);
        if (it == g_shown.end()) it = g_shown.emplace(e->r.key, 0.f).first;   // a new device fills up from empty
        float& v = it->second;
        float d = target - v;
        if (std::fabs(d) < 0.3f) v = target;
        else {
            v += d * 0.2f;
            moving = true;
        }
    }
    return moving;
}

void RenderWidget() {
    if (!g_widget) return;
    WidgetModel m = BuildWidgetModel();
    float s = ScaleFor(g_widget);
    int w = 0, h = 0;
    WidgetSize(m, s, w, h);
    if (!g_wcv.Ensure(w, h)) return;
    memset(g_wcv.bits, 0, (size_t)g_wcv.w * g_wcv.h * 4);
    PaintWidget(*g_wcv.img, m, g_look, s, g_wfx, !g_set.reduced);
    GdiFlush();
    SIZE sz{ g_wcv.w, g_wcv.h };
    POINT src{ 0, 0 };
    BLENDFUNCTION bf{ AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
    UpdateLayeredWindow(g_widget, nullptr, nullptr, &sz, g_wcv.dc, &src, 0, &bf, ULW_ALPHA);
}

// Starts the glide when a level changed (Smooth on), else draws the new levels straight away.
void WidgetLevelsChanged() {
    if (!g_widget) return;
    if (g_set.smooth && IsWindowVisible(g_widget)) {
        if (StepEase()) {
            SetTimer(g_msgWnd, TIMER_EASE, 16, nullptr);
            return;
        }
    } else {
        g_shown.clear();
    }
    RenderWidget();
}

SIZE WidgetPixelSize() {
    int w = 0, h = 0;
    WidgetSize(BuildWidgetModel(), ScaleFor(g_widget), w, h);
    return { w, h };
}

// ---- where the widget sits: remembered per monitor ----
// [WidgetPos] <monitor>=x,y holds the spot last used on each screen. WidgetMonitor is the screen it was on.
// With a screen unplugged the widget goes to the next one's spot; plug it back and it returns.
struct Mon {
    std::wstring name;
    RECT work{}, full{};
    bool primary = false;
};

std::vector<Mon> Monitors() {
    std::vector<Mon> v;
    EnumDisplayMonitors(nullptr, nullptr,
        [](HMONITOR h, HDC, LPRECT, LPARAM lp) -> BOOL {
            MONITORINFOEXW mi{};
            mi.cbSize = sizeof(mi);
            if (!GetMonitorInfoW(h, &mi)) return TRUE;
            Mon m;
            m.name = mi.szDevice;
            if (m.name.rfind(L"\\\\.\\", 0) == 0) m.name.erase(0, 4);
            m.work = mi.rcWork;
            m.full = mi.rcMonitor;
            m.primary = (mi.dwFlags & MONITORINFOF_PRIMARY) != 0;
            ((std::vector<Mon>*)lp)->push_back(m);
            return TRUE;
        }, (LPARAM)&v);
    return v;
}

const Mon* MonitorOf(const std::vector<Mon>& v, const RECT& r) {
    POINT c{ (r.left + r.right) / 2, (r.top + r.bottom) / 2 };
    const Mon* best = nullptr;
    long bestD = LONG_MAX;
    for (const Mon& m : v) {
        long dx = c.x < m.full.left ? m.full.left - c.x : c.x > m.full.right ? c.x - m.full.right : 0;
        long dy = c.y < m.full.top ? m.full.top - c.y : c.y > m.full.bottom ? c.y - m.full.bottom : 0;
        long d = dx * dx + dy * dy;
        if (d < bestD) {
            bestD = d;
            best = &m;
        }
    }
    return best;
}

bool LoadMonitorPos(const std::wstring& mon, POINT& p) {
    wchar_t buf[48] = {};
    GetPrivateProfileStringW(L"WidgetPos", mon.c_str(), L"", buf, 48, IniPath().c_str());
    long x, y;
    if (swscanf(buf, L"%ld,%ld", &x, &y) != 2) return false;
    p = { x, y };
    return true;
}

// Keeps the whole widget inside the work area of its screen.
void ClampToWork(int& x, int& y, const SIZE& sz, const RECT& work) {
    x = std::max((int)work.left, std::min(x, (int)work.right - (int)sz.cx));
    y = std::max((int)work.top, std::min(y, (int)work.bottom - (int)sz.cy));
}

void SaveWidgetPos() {
    if (!g_widget) return;
    RECT r;
    GetWindowRect(g_widget, &r);
    auto mons = Monitors();
    const Mon* m = MonitorOf(mons, r);
    if (!m) return;
    std::wstring v = Fmt(L"%ld,%ld", r.left, r.top);
    WritePrivateProfileStringW(L"WidgetPos", m->name.c_str(), v.c_str(), IniPath().c_str());
    WritePrivateProfileStringW(kAppName, L"WidgetMonitor", m->name.c_str(), IniPath().c_str());
    g_set.wx = r.left;
    g_set.wy = r.top;
    SetInt(L"WidgetX", r.left);
    SetInt(L"WidgetY", r.top);
}

void DefaultSpot(const Mon& m, const SIZE& sz, int dpi, int& x, int& y) {
    x = m.work.right - sz.cx - Sc(16, dpi);
    y = m.work.bottom - sz.cy - Sc(16, dpi);
}

void PlaceWidget(bool atStart, bool zorder = false) {
    if (!g_widget) return;
    int dpi = GetDpiForWindow(g_widget);
    if (!dpi) dpi = 96;
    SIZE sz = WidgetPixelSize();
    RECT wr;
    GetWindowRect(g_widget, &wr);
    int x = wr.left, y = wr.top;
    auto mons = Monitors();
    if (atStart && !mons.empty()) {
        // the screen it was last on, if it is still there; else the primary's remembered spot; else bottom right
        wchar_t last[48] = {};
        GetPrivateProfileStringW(kAppName, L"WidgetMonitor", L"", last, 48, IniPath().c_str());
        const Mon* use = nullptr;
        for (const Mon& m : mons)
            if (m.name == last) use = &m;
        if (!use)
            for (const Mon& m : mons)
                if (m.primary) use = &m;
        if (!use) use = &mons[0];
        POINT p;
        if (!LoadMonitorPos(use->name, p) && use->name == last && g_set.wx != INT_MIN) p = { g_set.wx, g_set.wy };
        else if (!LoadMonitorPos(use->name, p)) {
            DefaultSpot(*use, sz, dpi, x, y);
            p = { x, y };
        }
        x = p.x;
        y = p.y;
        RECT probe{ x, y, x + sz.cx, y + sz.cy };
        const Mon* at = MonitorOf(mons, probe);
        if (at) ClampToWork(x, y, sz, at->work);
    } else if (!mons.empty()) {
        // growing (more devices) or a screen change must not push the widget off its screen
        RECT probe{ x, y, x + sz.cx, y + sz.cy };
        if (const Mon* at = MonitorOf(mons, probe)) ClampToWork(x, y, sz, at->work);
    }
    // Only touch the z-order when asked: re-asserting HWND_NOTOPMOST on every refresh would pull
    // the widget above the window Anas is working in.
    UINT flags = SWP_NOACTIVATE | SWP_NOSIZE | (zorder ? 0 : SWP_NOZORDER);
    SetWindowPos(g_widget, g_set.onTop ? HWND_TOPMOST : HWND_NOTOPMOST, x, y, 0, 0, flags);
    RenderWidget();
}

void ResetWidgetPos() {
    if (!g_widget) return;
    WritePrivateProfileStringW(L"WidgetPos", nullptr, nullptr, IniPath().c_str());
    WritePrivateProfileStringW(kAppName, L"WidgetX", nullptr, IniPath().c_str());
    WritePrivateProfileStringW(kAppName, L"WidgetY", nullptr, IniPath().c_str());
    WritePrivateProfileStringW(kAppName, L"WidgetMonitor", nullptr, IniPath().c_str());
    g_set.wx = g_set.wy = INT_MIN;
    int dpi = GetDpiForWindow(g_widget);
    if (!dpi) dpi = 96;
    SIZE sz = WidgetPixelSize();
    RECT wr;
    GetWindowRect(g_widget, &wr);
    auto mons = Monitors();
    const Mon* m = MonitorOf(mons, wr);
    if (!m) return;
    int x, y;
    DefaultSpot(*m, sz, dpi, x, y);
    SetWindowPos(g_widget, nullptr, x, y, 0, 0, SWP_NOACTIVATE | SWP_NOSIZE | SWP_NOZORDER);
    RenderWidget();
}

void ShowWidget(bool show) {
    if (!g_widget) return;
    if (show) {
        PlaceWidget(false);
        ShowWindow(g_widget, SW_SHOWNOACTIVATE);
        WidgetLevelsChanged();
    } else {
        ShowWindow(g_widget, SW_HIDE);
    }
}

// Native menus (tray and widget) in the theme's light or dark style. uxtheme's SetPreferredAppMode (ordinal
// 135) and FlushMenuThemes (136) are what Explorer itself uses; missing on old builds = Windows' default menus.
void ThemeMenus() {
    static HMODULE ux = LoadLibraryW(L"uxtheme.dll");
    if (!ux) return;
    using SetMode = int(WINAPI*)(int);
    using Flush = void(WINAPI*)();
    auto set = (SetMode)GetProcAddress(ux, MAKEINTRESOURCEA(135));
    auto flush = (Flush)GetProcAddress(ux, MAKEINTRESOURCEA(136));
    if (set) set(2 /* ForceDark */);
    if (flush) flush();
}

// Theme, accent or zoom changed (from Settings or Minibar): everything that shows them redraws.
void LookChanged() {
    RebuildLook();
    ThemeMenus();
    if (g_widget) PlaceWidget(false);
    PanelRetheme();
}

std::wstring MenuText(std::wstring s) {
    for (size_t p = 0; (p = s.find(L'&', p)) != std::wstring::npos; p += 2) s.insert(p, 1, L'&');
    return s;
}

void SaveStatus();  // below, beside ApplyReadings

void DevicesChanged() {
    RefreshIcons(false);
    if (g_widget) PlaceWidget(false);
    PanelRefresh();
    SaveStatus();
}

// Hide / show, and the name a device is shown with. An empty name, or the device's own, means its own name.
void SetHidden(const std::wstring& key, bool hide, const std::wstring& label) {
    if (hide) {
        g_hidden[key] = label;
        SaveEntry(L"Hidden", key, &label);
    } else {
        g_hidden.erase(key);
        SaveEntry(L"Hidden", key, nullptr);
    }
}

void SetName(const std::wstring& key, std::wstring name) {
    while (!name.empty() && iswspace(name.back())) name.pop_back();
    while (!name.empty() && iswspace(name.front())) name.erase(0, 1);
    if (name.size() > 32) name.resize(32);
    auto dev = g_devs.find(key);
    if (name.empty() || (dev != g_devs.end() && name == dev->second.r.name)) {
        g_names.erase(key);
        SaveEntry(L"Names", key, nullptr);
    } else {
        g_names[key] = name;
        SaveEntry(L"Names", key, &name);
    }
    if (IsHidden(key)) {  // keep the label right while it is hidden
        std::wstring label = name.empty() && dev != g_devs.end() ? dev->second.r.name : name;
        if (!label.empty()) SetHidden(key, true, label);
    }
}

void HandleDeviceCommand(const KnownDevice& d, int action) {
    if (action == 0) {  // hide / show
        SetHidden(d.key, !d.hidden, d.label);
    } else if (action == 1) {  // rename: in the Settings window, right in the device's row
        PanelOpen(d.key);
        return;
    } else {  // original name
        g_names.erase(d.key);
        SaveEntry(L"Names", d.key, nullptr);
    }
    DevicesChanged();
}

// ---- menu -----------------------------------------------------------------------------------------

// Windows' own menu with the same items: only used if Juice's menu windows couldn't be made.
HMENU NativeMenu(const std::vector<MenuItem>& items) {
    HMENU m = CreatePopupMenu();
    for (auto& it : items) {
        if (it.separator) {
            AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
            continue;
        }
        UINT f = MF_STRING | (it.checked ? MF_CHECKED : 0) | (it.enabled ? 0 : MF_GRAYED);
        if (!it.sub.empty()) AppendMenuW(m, (f & ~MF_STRING) | MF_POPUP, (UINT_PTR)NativeMenu(it.sub), MenuText(it.text).c_str());
        else AppendMenuW(m, f, (UINT_PTR)it.id, MenuText(it.text).c_str());
        if (it.bold) SetMenuDefaultItem(m, (UINT)it.id, FALSE);
    }
    return m;
}

void ShowMenu(HWND owner) {
    // Short: everything else lives in the Settings window ("Open Juice").
    auto item = [](const wchar_t* text, int id, bool checked = false, bool enabled = true) {
        MenuItem m;
        m.text = text;
        m.id = id;
        m.checked = checked;
        m.enabled = enabled;
        return m;
    };
    MenuItem sep;
    sep.separator = true;
    std::vector<MenuItem> items;
    items.push_back(item(L"Open Juice", IDM_OPEN));
    items.back().bold = true;
    items.push_back(sep);
    items.push_back(item(L"Show widget", IDM_WIDGET, g_set.widget));
    items.push_back(item(L"Keep widget on top", IDM_ONTOP, g_set.onTop));
    auto known = KnownDevices();
    MenuItem devices = item(L"Devices", 0);
    for (size_t i = 0; i < known.size(); i++) {
        const KnownDevice& d = known[i];
        int base = IDM_DEVICE + (int)i * 3;
        MenuItem dev = item(L"", 0);
        dev.text = d.label + (d.hidden ? L"  (hidden)" : L"");
        dev.sub.push_back(item(L"Hidden", base, d.hidden));
        dev.sub.push_back(item(L"Rename...", base + 1));
        dev.sub.push_back(item(L"Use original name", base + 2, false, g_names.count(d.key) != 0));
        devices.sub.push_back(dev);
    }
    if (known.empty()) devices.sub.push_back(item(L"No devices yet", 0, false, false));
    items.push_back(devices);
    items.push_back(sep);
    items.push_back(item(L"Refresh now", IDM_REFRESH));
    items.push_back(item(L"Diagnostics...", IDM_DIAG));
    items.push_back(sep);
    items.push_back(item(L"Exit", IDM_EXIT));

    int got = RunMenu(owner, items);
    UINT cmd = got > 0 ? (UINT)got : 0;
    if (got < 0) {
        ThemeMenus();
        HMENU m = NativeMenu(items);
        POINT pt;
        GetCursorPos(&pt);
        SetForegroundWindow(owner);
        cmd = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_NONOTIFY, pt.x, pt.y, 0, owner, nullptr);
        PostMessageW(owner, WM_NULL, 0, 0);
        DestroyMenu(m);
    }
    if (!cmd) return;
    if (cmd == IDM_OPEN) {
        PanelOpen();
    } else if (cmd == IDM_WIDGET) {
        PanelAction(L"widget");
    } else if (cmd == IDM_ONTOP) {
        PanelAction(L"ontop");
    } else if (cmd >= IDM_DEVICE && (cmd - IDM_DEVICE) / 3 < known.size()) {
        HandleDeviceCommand(known[(cmd - IDM_DEVICE) / 3], (int)((cmd - IDM_DEVICE) % 3));
    } else if (cmd == IDM_REFRESH) {
        RequestPoll();
    } else if (cmd == IDM_DIAG) {
        RequestDiagnostics();
    } else if (cmd == IDM_EXIT) {
        DestroyWindow(g_msgWnd);
    }
}

// ---- readings -------------------------------------------------------------------------------------

// status.txt for Minibar: the devices shown in the tray (hidden ones left out), with their shown names.
void SaveStatus() {
    std::vector<StatusDev> v;
    for (Entry* e : Ordered()) v.push_back({ DisplayName(*e), e->r.kind, e->r.percent, e->r.charging });
    if (!WriteStatus(v)) {
        static bool logged = false;
        if (!logged) Log(L"couldn't write %ls", StatusPath().c_str());
        logged = true;
    }
}

void ApplyReadings(std::vector<Reading>& readings) {
    ULONGLONG now = AwakeMs();  // time the PC slept doesn't count as a device being gone
    std::set<std::wstring> seen;
    for (Reading& r : readings) {
        seen.insert(r.key);
        Entry& e = g_devs[r.key];
        int oldPct = e.r.percent;
        bool isNew = e.lastSeen == 0;
        std::wstring oldName = e.r.name;
        e.r = r;
        if (e.r.name.empty()) e.r.name = !oldName.empty() ? oldName : GenericName(e.r.kind);  // junk name from a sleeping device
        if (e.r.percent < 0 && oldPct >= 0) e.r.percent = oldPct;  // e.g. charging without a level: keep the last one
        e.stale = r.asleep;
        if (!r.asleep) e.lastSeen = now;
        else if (isNew) e.lastSeen = now;
        if (isNew) Log(L"found %ls (%ls): %d%%", e.r.name.c_str(), r.via.c_str(), r.percent);
    }
    for (auto it = g_devs.begin(); it != g_devs.end();) {
        Entry& e = it->second;
        if (!seen.count(it->first)) {
            e.stale = true;
            if (now - e.lastSeen > (ULONGLONG)e.r.graceSec * 1000) {
                Log(L"gone: %ls", e.r.name.c_str());
                if (e.iconAdded) DeleteIcon(e.iconId);
                if (e.icon) DestroyIcon(e.icon);
                it = g_devs.erase(it);
                continue;
            }
        }
        ++it;
    }
    RefreshIcons(false);
    CheckAlerts();
    if (g_widget && IsWindowVisible(g_widget)) {
        PlaceWidget(false);
        WidgetLevelsChanged();
    }
    PanelRefresh();
    SaveStatus();
}

void WriteDiagnostics(const std::wstring& text) {
    std::wstring path = DataDir() + L"\\diagnostics.txt";
    HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return;
    int bytes = WideCharToMultiByte(CP_UTF8, 0, text.c_str(), (int)text.size(), nullptr, 0, nullptr, nullptr);
    std::string utf8(bytes, 0);
    WideCharToMultiByte(CP_UTF8, 0, text.c_str(), (int)text.size(), utf8.data(), bytes, nullptr, nullptr);
    DWORD w;
    WriteFile(h, "\xEF\xBB\xBF", 3, &w, nullptr);
    WriteFile(h, utf8.data(), (DWORD)utf8.size(), &w, nullptr);
    CloseHandle(h);
    ShellExecuteW(nullptr, L"open", L"notepad.exe", (L"\"" + path + L"\"").c_str(), nullptr, SW_SHOWNORMAL);
}

// ---- window procedures ------------------------------------------------------------------------------

// The widget's own menu: small, in the kit's style (Settings, Refresh, Hide widget, Exit).
void ShowWidgetMenu() {
    auto item = [](const wchar_t* text, int id, bool bold = false) {
        MenuItem m;
        m.text = text;
        m.id = id;
        m.bold = bold;
        return m;
    };
    std::vector<MenuItem> items;
    items.push_back(item(L"Settings", IDM_OPEN, true));
    items.push_back(item(L"Refresh now", IDM_REFRESH));
    items.push_back(item(L"Hide widget", IDM_WIDGET));
    MenuItem sep;
    sep.separator = true;
    items.push_back(sep);
    items.push_back(item(L"Exit", IDM_EXIT));
    int got = RunMenu(g_msgWnd, items);
    if (got == IDM_OPEN) PanelOpen();
    else if (got == IDM_REFRESH) RequestPoll();
    else if (got == IDM_WIDGET) PanelAction(L"widget");
    else if (got == IDM_EXIT) DestroyWindow(g_msgWnd);
}

// Hover and press fade toward their targets; the timer runs only while something is still moving.
void WidgetFxStep(bool over, bool pressed) {
    float ht = over ? 1.f : 0.f, pt = pressed ? 1.f : 0.f;
    bool still = false;
    auto approach = [&](float& v, float t) {
        if (!g_set.smooth) {
            v = t;
            return;
        }
        float d = t - v;
        if (std::fabs(d) < 0.02f) v = t;
        else {
            v += d * 0.35f;
            still = true;
        }
    };
    approach(g_wfx.hover, ht);
    approach(g_wfx.press, pt);
    RenderWidget();
    if (still) SetTimer(g_msgWnd, TIMER_WFX, 16, nullptr);
    else KillTimer(g_msgWnd, TIMER_WFX);
}

// Why this is not a caption drag: Windows' own drag loop swallows the click, so nothing could ever open on a
// plain click. The widget decides itself: a press that stays put is a click, one that moves is a drag.
LRESULT CALLBACK WidgetProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
        case WM_SETCURSOR:
            if (LOWORD(lp) == HTCLIENT) {
                SetCursor(LoadCursorW(nullptr, g_gest.dragging ? IDC_SIZEALL : IDC_HAND));
                return TRUE;
            }
            break;
        case WM_MOUSEMOVE: {
            if (!g_wTrack) {
                TRACKMOUSEEVENT t{ sizeof(t), TME_LEAVE, hwnd, 0 };
                g_wTrack = TrackMouseEvent(&t) != FALSE;
            }
            POINT p;
            GetCursorPos(&p);
            if (g_gest.down) {
                if (g_gest.Move(p.x, p.y)) {
                    SetWindowPos(hwnd, nullptr, g_dragFrom.x + (p.x - g_gest.sx), g_dragFrom.y + (p.y - g_gest.sy), 0, 0,
                                 SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
                    if (g_wfx.press > 0) WidgetFxStep(true, false);
                }
            } else if (!g_wOver) {
                g_wOver = true;
                WidgetFxStep(true, false);
            }
            return 0;
        }
        case WM_MOUSELEAVE:
            g_wTrack = false;
            if (!g_gest.down) {
                g_wOver = false;
                WidgetFxStep(false, false);
            }
            return 0;
        case WM_LBUTTONDOWN: {
            POINT p;
            GetCursorPos(&p);
            RECT r;
            GetWindowRect(hwnd, &r);
            g_dragFrom = { r.left, r.top };
            UINT dpi = GetDpiForWindow(hwnd);
            g_gest.Press(p.x, p.y, GetSystemMetricsForDpi(SM_CXDRAG, dpi ? dpi : 96));
            SetCapture(hwnd);
            g_wOver = true;
            WidgetFxStep(true, true);
            return 0;
        }
        case WM_LBUTTONUP: {
            auto end = g_gest.Release();
            if (GetCapture() == hwnd) ReleaseCapture();
            POINT p;
            GetCursorPos(&p);
            RECT r;
            GetWindowRect(hwnd, &r);
            g_wOver = PtInRect(&r, p) != FALSE;
            WidgetFxStep(g_wOver, false);
            if (end == Gesture::End::Click) PanelOpen();
            else if (end == Gesture::End::Drag) {
                PlaceWidget(false);   // inside its screen's work area
                SaveWidgetPos();
            }
            return 0;
        }
        case WM_CAPTURECHANGED:
            g_gest.Cancel();
            return 0;
        case WM_RBUTTONUP:
            ShowWidgetMenu();
            return 0;
        case WM_CONTEXTMENU:
            return 0;   // the menu already showed on the button release
        case WM_DPICHANGED: {
            // Dragged onto a screen with other scaling: redraw at its scale right away (no stretched frame).
            RECT* r = (RECT*)lp;
            SetWindowPos(hwnd, nullptr, r->left, r->top, 0, 0, SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOSIZE);
            RenderWidget();
            return 0;
        }
        case WM_CLOSE:
            g_set.widget = false;
            SetInt(L"Widget", 0);
            ShowWindow(hwnd, SW_HIDE);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

LRESULT CALLBACK MsgProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == g_minibarTheme && g_minibarTheme) {
        // Minibar's "Apply to all apps" wrote Theme and Accent into settings.ini: take only those two.
        ThemeMode oldTheme = g_set.theme;
        gfx::ARGB oldAccent = g_set.accent;
        g_set.LoadLook();
        if (g_set.theme != oldTheme || g_set.accent != oldAccent) {
            Log(L"theme from Minibar: %ls %ls", ThemeName(g_set.theme), AccentHex(g_set.accent).c_str());
            LookChanged();
        }
        return 0;
    }
    if (msg == g_taskbarCreated && g_taskbarCreated) {
        // Explorer restarted: every icon has to be added again.
        for (auto& [k, e] : g_devs) e.iconAdded = false;
        g_placeholder = false;
        RefreshIcons(true);
        return 0;
    }
    switch (msg) {
        case WM_APP_POLL: {
            if (wp == 1) {
                std::unique_ptr<std::wstring> text((std::wstring*)lp);
                WriteDiagnostics(*text);
            } else {
                std::unique_ptr<std::vector<Reading>> r((std::vector<Reading>*)lp);
                ApplyReadings(*r);
            }
            return 0;
        }
        case WM_APP_TRAY: {
            // NOTIFYICON_VERSION_4 also sends the raw mouse messages; only these two events count,
            // otherwise every click would act twice.
            UINT ev = LOWORD(lp);
            if (ev == WM_CONTEXTMENU) ShowMenu(hwnd);
            else if (ev == NIN_SELECT || ev == NIN_KEYSELECT) {
                g_set.widget = !(g_widget && IsWindowVisible(g_widget));
                SetInt(L"Widget", g_set.widget);
                ShowWidget(g_set.widget);
                PanelRefresh();
            }
            return 0;
        }
        case WM_APP_EXIT:
            DestroyWindow(hwnd);   // same as Exit in the menu: icons removed, poller stopped
            return 0;
        case WM_APP_SHOW:
            // Juice opened again by hand: its window comes up (the widget too, as before).
            g_set.widget = true;
            SetInt(L"Widget", 1);
            ShowWidget(true);
            PanelOpen();
            return 0;
        case WM_TIMER:
            if (wp == TIMER_HOUSEKEEPING) {
                // Age out quiet devices without waiting for the next poll result.
                ULONGLONG now = AwakeMs();
                bool changed = false;
                for (auto& [k, e] : g_devs)
                    if (!e.stale && now - e.lastSeen > 100 * 1000) {
                        e.stale = true;
                        changed = true;
                    }
                if (changed) {
                    RefreshIcons(false);
                    RenderWidget();
                    PanelRefresh();
                }
                CheckAlerts();  // delivers alerts held back during games
                RefreshIcons(false);  // tooltips show "last seen" minutes
                ULONGLONG awake = AwakeMs(), hb = PollerHeartbeat();
                auto olderThan5Min = [&](ULONGLONG t) { return t < awake && awake - t > 5 * 60 * 1000; };
                if (olderThan5Min(hb) && olderThan5Min(g_startTick) && (g_resumeAt == 0 || olderThan5Min(g_resumeAt))) {
                    Log(L"watchdog: poller stuck for over 5 minutes - restarting");
                    RelaunchSelf();
                    for (auto& [k2, e2] : g_devs)
                        if (e2.iconAdded) DeleteIcon(e2.iconId);
                    ExitProcess(2);
                }
            } else if (wp == TIMER_DEVCHANGE || wp == TIMER_RESUME) {
                KillTimer(hwnd, wp);
                RequestPoll();
            } else if (wp == TIMER_EASE) {
                if (!StepEase() || !g_set.smooth || !g_widget || !IsWindowVisible(g_widget)) KillTimer(hwnd, wp);
                RenderWidget();
            } else if (wp == TIMER_PROMOTE) {
                KillTimer(hwnd, wp);
                PromoteIcons();
            } else if (wp == TIMER_WFX) {
                WidgetFxStep(g_wOver, g_gest.down);
            }
            return 0;
        case WM_DEVICECHANGE:
            if (wp == DBT_DEVNODES_CHANGED || wp == DBT_DEVICEARRIVAL || wp == DBT_DEVICEREMOVECOMPLETE)
                SetTimer(hwnd, TIMER_DEVCHANGE, 3000, nullptr);
            return TRUE;
        case WM_POWERBROADCAST:
            if (wp == PBT_APMRESUMEAUTOMATIC || wp == PBT_APMRESUMESUSPEND) {
                g_resumeAt = AwakeMs();
                SetTimer(hwnd, TIMER_RESUME, 8000, nullptr);
            }
            return TRUE;
        case WM_SETTINGCHANGE:
            if (lp && !wcscmp((const wchar_t*)lp, L"ImmersiveColorSet")) {
                RefreshIcons(true);
                ThemeMenus();
            }
            return 0;
        case WM_DPICHANGED:
        case WM_DISPLAYCHANGE:
            RefreshIcons(true);
            if (g_widget) PlaceWidget(false);
            return 0;
        case WM_QUERYENDSESSION:
            return TRUE;
        case WM_DESTROY:
            KillTimer(hwnd, TIMER_HOUSEKEEPING);
            for (auto& [k, e] : g_devs)
                if (e.iconAdded) DeleteIcon(e.iconId);
            if (g_placeholder) DeleteIcon(kPlaceholderIcon);
            PanelDestroy();
            ClearStatus();   // Minibar hides its Devices block once Juice is gone
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

void EnableDpiAwareness() {
    using Fn = BOOL(WINAPI*)(DPI_AWARENESS_CONTEXT);
    auto fn = (Fn)GetProcAddress(GetModuleHandleW(L"user32.dll"), "SetProcessDpiAwarenessContext");
    if (fn) fn(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
}

}  // namespace

// ---- what the Settings window (panel.cpp) shows and does ---------------------------------------------

PanelModel BuildPanelModel() {
    PanelModel m;
    for (const KnownDevice& k : KnownDevices()) {
        auto it = g_devs.find(k.key);
        if (it != g_devs.end()) {
            m.devices.push_back(RowFor(it->second));
        } else {   // hidden and switched off right now
            DevRow d;
            d.key = k.key;
            d.name = k.label;
            d.hidden = true;
            d.present = false;
            d.tone = Tone::Stale;
            m.devices.push_back(d);
        }
    }
    m.widget = g_widget && IsWindowVisible(g_widget);
    m.onTop = g_set.onTop;
    m.names = g_set.showNames;
    m.smooth = g_set.smooth;
    m.reduced = g_set.reduced;
    m.autostart = AutostartActive();
    m.theme = g_set.theme;
    m.accent = g_set.accent;
    m.zoom = g_set.zoom;
    m.iconStyle = g_set.iconStyle;
    m.alertAt = g_set.alertAt;
    m.widgetStyle = ParseWidgetStyle(g_set.widgetStyle);
    m.version = L"1.7.0";
    return m;
}

const Look& AppLook() { return g_look; }
int AppZoom() { return g_set.zoom; }
bool AppSmooth() { return g_set.smooth; }
bool AppReduced() { return g_set.reduced; }

// The colour dialog shows an accent live without saving it; OK saves it, Cancel puts the old one back.
void AppPreviewAccent(gfx::ARGB accent) {
    g_look = MakeLook(g_set.theme, accent);
}

std::wstring PanelCurrentName(const std::wstring& key) {
    auto it = g_devs.find(key);
    if (it != g_devs.end()) return DisplayName(it->second);
    auto n = g_names.find(key);
    if (n != g_names.end()) return n->second;
    auto h = g_hidden.find(key);
    return h != g_hidden.end() ? h->second : L"";
}

void PanelRename(const std::wstring& key, const std::wstring& name) {
    SetName(key, name);
    DevicesChanged();
}

void PanelAction(const std::wstring& tag) {
    auto arg = [&](const wchar_t* prefix) -> int {
        size_t n = wcslen(prefix);
        return tag.compare(0, n, prefix) == 0 ? _wtoi(tag.c_str() + n) : -1;
    };
    auto keyOf = [&](const wchar_t* prefix) -> std::wstring {
        size_t n = wcslen(prefix);
        return tag.compare(0, n, prefix) == 0 ? tag.substr(n) : L"";
    };
    if (tag == L"widget") {
        g_set.widget = !(g_widget && IsWindowVisible(g_widget));
        SetInt(L"Widget", g_set.widget);
        ShowWidget(g_set.widget);
    } else if (tag == L"ontop") {
        g_set.onTop = !g_set.onTop;
        SetInt(L"WidgetOnTop", g_set.onTop);
        PlaceWidget(false, true);
    } else if (tag == L"names") {
        g_set.showNames = !g_set.showNames;
        SetInt(L"WidgetNames", g_set.showNames);
        PlaceWidget(false);
    } else if (tag == L"smooth") {
        g_set.smooth = !g_set.smooth;
        SetInt(L"Smooth", g_set.smooth);
        g_shown.clear();
        RenderWidget();
    } else if (tag == L"autostart") {
        bool on = !AutostartActive();
        g_set.autostart = on;
        SetInt(L"Autostart", on);
        SetAutostart(on);
    } else if (tag == L"reduced") {
        g_set.reduced = !g_set.reduced;
        SetInt(L"ReducedEffects", g_set.reduced);
        RenderWidget();
    } else if (int ws = arg(L"wstyle:"); ws >= 0 && ws <= 2) {
        g_set.widgetStyle = ws;
        SetInt(L"WidgetStyle", ws);
        PlaceWidget(false);
    } else if (tag == L"resetpos") {
        ResetWidgetPos();
    } else if (tag == L"resetorder") {
        g_order.clear();
        SaveOrder();
        DevicesChanged();
        return;
    } else if (std::wstring k = keyOf(L"moveup:"); !k.empty()) {
        int i = 0;
        for (const KnownDevice& d : KnownDevices()) {
            if (d.key == k) break;
            i++;
        }
        MoveDevice(k, i - 1);
        DevicesChanged();
        return;
    } else if (std::wstring k = keyOf(L"movedown:"); !k.empty()) {
        int i = 0;
        for (const KnownDevice& d : KnownDevices()) {
            if (d.key == k) break;
            i++;
        }
        MoveDevice(k, i + 1);
        DevicesChanged();
        return;
    } else if (std::wstring k = keyOf(L"moveto:"); !k.empty()) {
        size_t c = k.rfind(L':');
        if (c != std::wstring::npos) MoveDevice(k.substr(0, c), _wtoi(k.c_str() + c + 1));
        DevicesChanged();
        return;
    } else if (std::wstring k = keyOf(L"vis:"); !k.empty()) {
        SetHidden(k, !IsHidden(k), PanelCurrentName(k));
        DevicesChanged();
        return;
    } else if (int t = arg(L"theme:"); t == 0 || t == 1) {
        if ((ThemeMode)t == g_set.theme) return;
        g_set.theme = (ThemeMode)t;
        SaveTheme();
        LookChanged();
        return;
    } else if (tag == L"accentreset") {
        if (g_set.accent == kDefaultAccent) return;
        g_set.accent = kDefaultAccent;
        SaveAccent();
        LookChanged();
        return;
    } else if (int a = arg(L"accent:"); a >= 0 && a < (int)AccentSwatches().size()) {
        g_set.accent = AccentSwatches()[a];
        SaveAccent();
        LookChanged();
        return;
    } else if (tag.compare(0, 10, L"accenthex:") == 0) {   // the custom colour picker's OK
        gfx::ARGB c;
        if (!ParseAccent(tag.substr(10), c)) return;
        if (c == g_set.accent) {   // the live preview may have changed the look already: put it right
            RebuildLook();
            PanelRetheme();
            return;
        }
        g_set.accent = c;
        SaveAccent();
        LookChanged();
        return;
    } else if (tag == L"zoomreset") {
        if (g_set.zoom == 100) return;
        g_set.zoom = 100;
        SetInt(L"Zoom", 100);
        LookChanged();
        return;
    } else if (int z = arg(L"zoom:"); z >= 0 && z < (int)ZoomSteps().size()) {
        if (ZoomSteps()[z] == g_set.zoom) return;
        g_set.zoom = ZoomSteps()[z];
        SetInt(L"Zoom", g_set.zoom);
        LookChanged();
        return;
    } else if (int st = arg(L"style:"); st == 0 || st == 1) {
        g_set.iconStyle = st;
        SetInt(L"IconStyle", st);
        RefreshIcons(true);
    } else if (int al = arg(L"alert:"); al >= 0 && al <= 5) {
        const int steps[] = { 0, 10, 15, 20, 25, 30 };
        g_set.alertAt = steps[al];
        SetInt(L"AlertAt", g_set.alertAt);
        g_alerted.clear();
        RefreshIcons(true);
        CheckAlerts();
        RenderWidget();
    } else if (tag == L"refresh") {
        RequestPoll();
    } else if (tag == L"diag") {
        RequestDiagnostics();
    } else if (tag == L"exit") {
        DestroyWindow(g_msgWnd);
        return;
    } else if (std::wstring k = keyOf(L"hide:"); !k.empty()) {
        SetHidden(k, true, PanelCurrentName(k));
        DevicesChanged();
        return;
    } else if (std::wstring k2 = keyOf(L"show:"); !k2.empty()) {
        SetHidden(k2, false, L"");
        DevicesChanged();
        return;
    } else if (int zs = arg(L"zoomstep:"); zs == 0 || zs == 2) {   // Ctrl + wheel: 0 = smaller, 2 = bigger
        int nz = ZoomStep(g_set.zoom, zs == 2 ? 1 : -1);
        if (nz == g_set.zoom) return;
        g_set.zoom = nz;
        SetInt(L"Zoom", g_set.zoom);
        LookChanged();
        return;
    }
    PanelRefresh();
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR cmdLine, int) {
    g_inst = inst;
    g_startTick = AwakeMs();
    SetUnhandledExceptionFilter(CrashFilter);
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    EnableDpiAwareness();
    bool restarted = cmdLine && wcsstr(cmdLine, L"--restarted");
    if (cmdLine && wcsstr(cmdLine, L"--exit")) {
        // asked to close a running Juice; never starts one
        HWND other = FindWindowW(kMsgClass, nullptr);
        if (other) PostMessageW(other, WM_APP_EXIT, 0, 0);
        return 0;
    }

    // One copy only. A restart waits for the old copy to finish exiting.
    HANDLE mutex = nullptr;
    for (int i = 0; i < (restarted ? 50 : 1); i++) {
        mutex = CreateMutexW(nullptr, TRUE, kMutexName);
        if (GetLastError() != ERROR_ALREADY_EXISTS) break;
        CloseHandle(mutex);
        mutex = nullptr;
        if (restarted) Sleep(200);
    }
    if (!mutex) {
        // Only someone opening Juice by hand means "show the widget"; a startup launch must not.
        bool background = restarted || (cmdLine && wcsstr(cmdLine, L"--autostart"));
        HWND other = FindWindowW(kMsgClass, nullptr);
        if (other && !background) {
            DWORD pid = 0;
            GetWindowThreadProcessId(other, &pid);
            AllowSetForegroundWindow(pid);   // so its window can come to the front
            PostMessageW(other, WM_APP_SHOW, 0, 0);
        }
        return 0;
    }

    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    IconsInit();
    g_firstRun = GetInt(L"FirstRunDone", 0) == 0;
    g_set.Load();
    g_names = LoadSection(L"Names");
    g_hidden = LoadSection(L"Hidden");
    LoadOrder();
    if (g_firstRun) SetInt(L"FirstRunDone", 1);
    // Theme and Accent always sit in [Juice], so Minibar's Apply to all finds them there (it adds a missing
    // key at the end of the file, which could be another section).
    {
        wchar_t probe[32] = {};
        GetPrivateProfileStringW(kAppName, L"Theme", L"", probe, 32, IniPath().c_str());
        if (!probe[0]) SaveTheme();
        GetPrivateProfileStringW(kAppName, L"Accent", L"", probe, 32, IniPath().c_str());
        if (!probe[0]) SaveAccent();
    }
    RebuildLook();
    ThemeMenus();
    if (g_set.autostart && (g_firstRun || AutostartActive())) SetAutostart(true);  // keeps the path current if the app moved
    Log(L"Juice started%ls (data in %ls)", restarted ? L" after a restart" : L"", DataDir().c_str());

    // Windows restarts the app if it ever hangs or crashes (after it has run for a minute).
    RegisterApplicationRestart(L"--restarted", RESTART_NO_PATCH | RESTART_NO_REBOOT);

    WNDCLASSEXW wc{ sizeof(wc) };
    wc.lpfnWndProc = MsgProc;
    wc.hInstance = inst;
    wc.lpszClassName = kMsgClass;
    RegisterClassExW(&wc);
    // A hidden top-level window (not message-only) so it receives TaskbarCreated and device broadcasts.
    g_msgWnd = CreateWindowExW(WS_EX_TOOLWINDOW, kMsgClass, kAppName, WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, inst, nullptr);
    g_taskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
    ChangeWindowMessageFilterEx(g_msgWnd, g_taskbarCreated, MSGFLT_ALLOW, nullptr);
    g_minibarTheme = RegisterWindowMessageW(L"Minibar.Theme.v1");
    if (g_minibarTheme) ChangeWindowMessageFilterEx(g_msgWnd, g_minibarTheme, MSGFLT_ALLOW, nullptr);

    WNDCLASSEXW ww{ sizeof(ww) };
    ww.lpfnWndProc = WidgetProc;
    ww.hInstance = inst;
    ww.lpszClassName = kWidgetClass;
    ww.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    RegisterClassExW(&ww);
    g_widget = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_LAYERED | WS_EX_NOACTIVATE, kWidgetClass, L"Juice", WS_POPUP, 0, 0, 10, 10,
                               nullptr, nullptr, inst, nullptr);
    if (g_widget) {
        PlaceWidget(true, true);
        if (g_set.widget) ShowWindow(g_widget, SW_SHOWNOACTIVATE);
    }

    RefreshIcons(true);
    if (g_firstRun) {
        NOTIFYICONDATAW nid;
        FillNid(nid, kPlaceholderIcon);
        nid.uFlags = NIF_INFO;
        nid.dwInfoFlags = NIIF_INFO;
        wcscpy(nid.szInfoTitle, L"Juice is running");
        wcscpy(nid.szInfo, L"Your devices' battery levels will appear in the taskbar and the widget. It starts with Windows.");
        Shell_NotifyIconW(NIM_MODIFY, &nid);
    }
    SetTimer(g_msgWnd, TIMER_HOUSEKEEPING, 20 * 1000, nullptr);
    StartPoller(g_msgWnd, WM_APP_POLL);

    MSG m;
    while (GetMessageW(&m, nullptr, 0, 0) > 0) {
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    g_exiting = true;
    if (!StopPoller()) {
        // A device call is still blocked. Freeing shared state under it could crash, so leave now.
        Log(L"Juice exited (poller still busy)");
        TerminateProcess(GetCurrentProcess(), 0);
    }
    g_wcv.Free();   // its GDI+ picture must go before GDI+ does
    IconsShutdown();
    Log(L"Juice exited");
    if (mutex) {
        ReleaseMutex(mutex);
        CloseHandle(mutex);
    }
    return 0;
}
