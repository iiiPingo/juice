// gesture: the widget's mouse rules, portable so tests can drive them without a window.
// A press that never moves past the drag distance and is released is a click (opens Juice).
// Moving past the distance while pressed turns it into a drag; a drag never ends in a click.
#pragma once

#include <cstdlib>

struct Gesture {
    enum class End { None, Click, Drag };
    bool down = false, dragging = false;
    int sx = 0, sy = 0;     // where the press happened (screen pixels)
    int threshold = 4;      // pixels, scaled by the caller for the screen

    void Press(int x, int y, int dragDistance) {
        down = true;
        dragging = false;
        sx = x;
        sy = y;
        threshold = dragDistance < 1 ? 1 : dragDistance;
    }
    // true once the mouse is far enough away from where it was pressed to count as a drag
    bool Move(int x, int y) {
        if (!down) return false;
        if (!dragging && (std::abs(x - sx) >= threshold || std::abs(y - sy) >= threshold)) dragging = true;
        return dragging;
    }
    End Release() {
        if (!down) return End::None;
        down = false;
        End e = dragging ? End::Drag : End::Click;
        dragging = false;
        return e;
    }
    void Cancel() {   // capture lost, window hidden: neither a click nor a drag
        down = false;
        dragging = false;
    }
};
