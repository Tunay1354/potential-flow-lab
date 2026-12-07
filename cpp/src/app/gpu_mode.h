// gpu_mode.h — who draws the plot: the graphics card (always, if it can) or the processor (V2-20; 1.x app/gpu.py).
//
// 2.0 draws on the graphics card from the start; the processor (the shader's C++ twin, plot/field_render) is the
// fallback: no OpenGL 3.3 on this computer, or the last run ended while the card was drawing (a driver crash —
// SessionGuard), or the user unticked the GPU box in the header (View → Draw with the graphics card). Switching is
// immediate (no restart: both live in the same plot).
//
// Settings (QSettings): gpu/on_card — the box (true by default).
#pragma once

#include "app/hardware.h"

#include <QLockFile>
#include <QString>

namespace flowy::gpu {

bool onCardWanted();                 // the GPU box as the user left it
void setOnCardWanted(bool on);

// a lock file held while the graphics card draws (like app/recovery): a lock left by a program that is gone = it
// ended abnormally while the card drew → the next start draws with the processor and says so
class SessionGuard {
public:
    explicit SessionGuard(const QString &folder = QString());   // default: the data folder's gpu/
    ~SessionGuard();
    void hold();
    void release();
    bool holding() const { return lock_.isLocked(); }
    bool crashedBefore();            // a lock of a program that is gone (removed now: reported once)

private:
    QString folder_, path_;
    QLockFile lock_;
};

// what the start found and decided (main.cpp; a window rebuilt by View → Frame rate reads it again). known = false:
// no start ran (the tests): the plot draws on the card if it can.
struct Startup {
    bool known = false;
    hardware::Facts facts;
    bool crashedBefore = false;      // the last run ended while the card drew: this one starts on the processor
    bool onCard = true;              // the decision
};
Startup &startup();
SessionGuard &guard();               // this program's lock (held while the card draws)

}  // namespace flowy::gpu
