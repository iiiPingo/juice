// panelcore: what the Settings window's two source files share. panel.cpp is the window (paint pipeline, animation,
// input); pages.cpp lays out the sidebar and the six pages. Nothing outside those two includes this.
//
// How a frame works (the answer to "laggy, choppy"): the page is laid out once into a list of draw commands and
// hit boxes (Build). A frame only repaints the dirty rectangles: the commands that are still moving report
// their own bounds, so a hover fade touches one button, not the window. The scrolling list is shifted with a
// blit and only the strip that was uncovered is painted.
#pragma once

#include "common.h"

#include <cstring>
#include <cwchar>
#include <functional>
#include <set>

namespace panel {

using gfx::RectF;

struct Cmd {
    RectF b;                         // everything it can paint, with room for halo and bloom (see `body`)
    uint64_t sig = 0;                // what it shows that is not animated; a change repaints it
    bool body = false;               // in the scrolling list: x in window pixels, y from the top of the list
    std::function<void(const ui::Ui&)> fn;
};

struct HitRec {
    std::wstring id;
    RectF r;                         // same space as Cmd::b
    float rad = 8;
    bool focusable = true, body = false, drag = false;
    int layer = 0;                   // the colour dialog's controls sit above the page
    std::wstring tip;                // shown in full when the mouse rests on it (text that was cut short)
};

enum Section { kGeneral, kWidget, kDevices, kAlerts, kStartup, kDiagnostics, kSections };

struct Win {
    HWND wnd = nullptr, edit = nullptr, hexEdit = nullptr;
    Canvas32 cv;
    PanelModel model;
    float s = 1;                     // device pixels per kit pixel
    int W = 0, H = 0;                // client size, pixels

    float navShown = 188;            // the side list's width in kit pixels while it folds or opens (animated)

    // the layout (rebuilt by Build)
    std::vector<Cmd> cmds, prevCmds;
    std::vector<HitRec> hits;
    RectF navR, cardR, bodyR;
    float contentH = 0;
    int section = kGeneral;
    bool collapsed = false;

    // motion
    drinkkit::Animator anim;
    int64_t now = 0;
    std::wstring hoverId, pressId, tapId, focusId;
    int64_t tapAt = 0;
    std::map<std::wstring, int64_t> pulses;
    KeyMode keys;
    float scroll = 0, scrollTarget = 0;   // pixels
    bool dragThumb = false;
    float dragOffset = 0;

    // what needs painting
    std::vector<RECT> dirty;
    bool all = true;                 // everything (first frame, resize, theme)

    // corner light
    CornerLight light;
    float driftX = 0, driftY = 0, pace = 0;
    double phase = 0;
    int64_t lastInput = 0, lastTick = 0;
    bool active = false, driftOn = false;
    RECT glowArea{};

    // tips
    std::wstring tipText, tipFor;
    int64_t hoverAt = 0;

    // rename and colour dialog
    std::wstring editing;            // key of the device being renamed
    bool pickOpen = false;
    float hue = 0, sat = 1, val = 1;
    gfx::ARGB pickOld = 0;
    std::wstring dragPick;           // "pick.sv" / "pick.hue" while the mouse drags in it
    bool settingHex = false;
    RectF hexBox, editBox;           // where the real text boxes sit (window coordinates)

    // the device list being re-ordered by hand
    std::wstring dragDev;
    float dragDevY = 0, dragDevGrab = 0;
    int dragDevTo = 0;
    float devListTop = 0, devRowH = 0;   // set by the Devices page (list space)
    bool hoverTracking = false;

    // frame statistics ([Juice] FrameStats=1)
    bool stats = false;
    std::vector<double> frameEnds;
    double msSum = 0, msMax = 0, lastLog = 0;
    int frames = 0, scrollFrames = 0;
    std::wstring statsText;
};

extern Win st;

// ---- panel.cpp ----
int64_t NowMs();
std::string Key(const std::wstring& id);                          // animator keys are UTF-8
ui::Fx FxOf(const std::wstring& id);                              // hover, press and click bloom for a control
void Invalidate(const RectF& r);                                   // window coordinates
void InvalidateAll();
void InvalidateCmd(const Cmd& c);
void Wake();                                                       // something moves: ask for frames
void Rebuild();                                                    // lay the page out again and repaint what changed
void Click(const std::wstring& id);
void StartRename(const std::wstring& key);
void PickOpen();
void PickDone(bool ok);
void PickColourChanged();
float MaxScroll();
void SetSection(int i);
gfx::ARGB PickColour();
void PlaceEdits();
void Present(const RECT& r);
bool Reduced();

// ---- pages.cpp ----
void Build();                                                      // fills g.cmds / g.hits / g.contentH from g.model
const wchar_t* SectionName(int i);
void PaintBackdrop(gfx::Image& img, const RECT& r);                // canvas, sidebar fill and corner light under a rectangle

}  // namespace panel
