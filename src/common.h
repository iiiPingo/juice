// Juice - battery levels of Anas's wireless devices in the Windows taskbar.
#pragma once

#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#ifndef WINVER
#define WINVER 0x0A00
#endif
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#ifndef NTDDI_VERSION
#define NTDDI_VERSION 0x0A000006
#endif

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <map>
#include <memory>
#include <string>
#include <vector>

#include "view.h"   // Kind, Sym, ThemeMode, Look and the drawing shared with the tests (no windows.h inside)

// One reading from one poll.
struct Reading {
    std::wstring key;    // stable identity (also decides the tray icon id)
    std::wstring name;   // shown to the user
    Kind kind = Kind::Other;
    int percent = -1;    // 0..100, -1 = unknown
    bool charging = false;
    bool asleep = false; // device known but not answering right now (show last value greyed)
    // Earbuds: per-bud detail (-1 = not reported)
    bool buds = false;
    int left = -1, right = -1, box = -1;
    bool leftChg = false, rightChg = false, boxChg = false;
    std::wstring via;    // "Bluetooth", "2.4 GHz receiver", ...
    int graceSec = 120;  // how long the last value stays on screen after the device goes quiet
    std::wstring btContainer;  // set on Windows' generic Bluetooth readings
    std::vector<std::wstring> sameAs;  // Bluetooth containers this dedicated reading replaces
    bool gamesir = false;  // a GameSir pad, from any source (see MergeGameSir)
    bool exact = false;    // the vendor's own battery value, preferred over Windows' when merging
    bool noAlert = false;  // the value may belong to someone else's device: show it, never alert on it
};

// ---- util.cpp ----
void Log(const wchar_t* fmt, ...);
std::wstring DataDir();          // folder next to the exe if writable, else %APPDATA%\Juice
std::wstring ExePath();
std::wstring Hex4(unsigned v);
std::wstring Fmt(const wchar_t* fmt, ...);
bool IsJunkName(const std::wstring& name);  // garbage a sleeping device can report, e.g. "ZZZZZZZZ"
ULONGLONG AwakeMs();             // milliseconds, not counting time the PC was asleep

// ---- icons.cpp (tray icons, fonts, pictures to windows) ----
void IconsInit();      // GDI+ and the Lexend fonts built into Juice.exe
void IconsShutdown();
HICON MakeDeviceIcon(Kind kind, int pct, COLORREF fg, COLORREF fill, int size);
HICON MakeNumberIcon(const std::wstring& text, COLORREF color, int size);
HICON ImageToIcon(gfx::Image& img);
inline gfx::ARGB ToArgb(COLORREF c) { return gfx::Argb(255, GetRValue(c), GetGValue(c), GetBValue(c)); }
inline COLORREF ToColorRef(gfx::ARGB c) { return RGB(gfx::R(c), gfx::G(c), gfx::B(c)); }

// A 32-bit top-down DIB section that gfx draws straight into (the widget and the Settings window).
struct Canvas32 {
    HDC dc = nullptr;
    HBITMAP bmp = nullptr;
    HGDIOBJ old = nullptr;
    void* bits = nullptr;
    int w = 0, h = 0;
    std::unique_ptr<gfx::Image> img;
    bool Ensure(int width, int height);   // keeps the bitmap when the size is the same
    void Free();
    ~Canvas32() { Free(); }
};

// ---- panel.cpp (the Settings window) ----
// main.cpp supplies these, so the window never touches Juice's state directly.
PanelModel BuildPanelModel();
const Look& AppLook();
int AppZoom();
bool AppSmooth();
bool AppReduced();
void AppPreviewAccent(gfx::ARGB accent);   // shows an accent without saving it (the colour dialog)
void PanelAction(const std::wstring& tag);                       // a switch, choice or button was used
void PanelRename(const std::wstring& key, const std::wstring& name);   // empty name = the device's own name
std::wstring PanelCurrentName(const std::wstring& key);
// The window itself.
void PanelOpen(const std::wstring& renameKey = L"");   // shows (or brings forward) Settings; optionally starts a rename
void PanelRefresh();     // the model changed: repaint
void PanelRetheme();     // theme, accent or zoom changed
bool PanelIsOpen();
void PanelDestroy();

// ---- menu.cpp (the right-click menu) ----
// Shows the menu at the cursor and waits: the picked item's id, 0 when it was dismissed, -1 when its windows
// couldn't be made (the caller then shows Windows' own menu).
int RunMenu(HWND owner, const std::vector<MenuItem>& items);

// ---- hid.cpp ----
struct HidInfo {
    std::wstring path, product;
    USHORT vid = 0, pid = 0, page = 0, usage = 0;
    USHORT inLen = 0, outLen = 0, featLen = 0;
    int iface = -1;  // from "&mi_xx" in the path, -1 if none
    std::wstring physical;   // identifies the physical device across its interfaces
    std::wstring container;  // Windows' device container id
    bool bluetooth = false;  // this collection runs over Bluetooth
};
std::vector<HidInfo> EnumHid();
std::wstring ReceiverTag(const std::vector<HidInfo>& all, const HidInfo& c);

class Hid {
public:
    ~Hid() { Close(); }
    bool Open(const HidInfo& c, bool write = true);
    bool OpenNoAccess(const HidInfo& c);  // feature reports only
    void Close();
    bool ok() const { return h_ != INVALID_HANDLE_VALUE; }
    bool Failed() const { return failed_; }  // the handle died (device removed, driver stuck): reopen it
    const HidInfo& info() const { return c_; }
    bool Write(const std::vector<BYTE>& data, int timeoutMs = 500);
    // Reads one input report (leading report id 0 dropped, like hidapi). Returns bytes or -1.
    int Read(std::vector<BYTE>& out, int timeoutMs);
    void Flush();
    bool SetFeature(const std::vector<BYTE>& data);
    bool GetFeature(BYTE id, std::vector<BYTE>& out);

private:
    HANDLE h_ = INVALID_HANDLE_VALUE;
    bool overlapped_ = false;
    bool failed_ = false;
    HidInfo c_;
};

// ---- pollers (devices.cpp, airpods.cpp, gamepad.cpp) ----
struct PollContext {
    std::vector<HidInfo> hid;
    std::vector<Reading> out;
    std::wstring* diag = nullptr;  // non-null while building a diagnostics report
    void D(const std::wstring& line) {
        if (diag) { *diag += line; *diag += L"\r\n"; }
    }
};

void PollBluetooth(PollContext& ctx);
void PollAirPods(PollContext& ctx);
void PollSteelSeries(PollContext& ctx);
void PollMice(PollContext& ctx);
void PollGamepads(PollContext& ctx);
int BestBattery(const std::vector<int>& levels);
void MergeGameSir(std::vector<Reading>& out, int receivers);
void PollLogitech(PollContext& ctx);   // vendors.cpp
void ShutdownPollers();

// ---- poller.cpp ----
void StartPoller(HWND notify, UINT msg);  // posts msg with a heap std::vector<Reading>* in lParam
void RequestPoll();
void RequestDiagnostics();                // posts msg with wParam=1 and a heap std::wstring* in lParam
ULONGLONG PollerHeartbeat();
bool StopPoller();                        // false if the thread is still running after the wait

// ---- status.cpp (status.txt for Minibar's side menu) ----
struct StatusDev {
    std::wstring name;
    Kind kind = Kind::Other;
    int percent = -1;
    bool charging = false;
};
const wchar_t* KindWord(Kind k);
std::string StatusText(const std::vector<StatusDev>& devs, const std::wstring& updated);  // UTF-8
std::wstring StatusPath();
bool WriteStatus(const std::vector<StatusDev>& devs);
void ClearStatus();
