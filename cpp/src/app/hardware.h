// hardware.h — what the program finds about this computer (1.x app/hardware.py, V2-20): the processor, memory,
// graphics cards, the OpenGL the program gets and the screens. Shown on the loading screen, in Help → Your
// computer… and written to the log; the start decides from it whether the plot can draw on the graphics card.
//
// The OpenGL check makes a small offscreen context with the plot's own format (OpenGL 3.3 core): the same driver
// and card the window will get (laptops: Flowy.exe asks for the strong card itself — NvOptimusEnablement /
// AmdPowerXpressRequestHighPerformance in main.cpp).
#pragma once

#include <QString>
#include <QStringList>

#include <vector>

namespace flowy::hardware {

struct OpenGl {
    bool ok = false;                 // an OpenGL 3.3 core context works: the plot can draw on the card
    int major = 0, minor = 0;
    QString vendor, renderer, version;
    bool software = false;           // no graphics card behind it (llvmpipe, Microsoft Basic Render …)
    QString error;
};

struct Adapter {                     // a graphics card Windows knows (Linux: none listed)
    QString name;
    double memoryGb = 0.0;           // its own memory (0: shares the main memory)
    bool software = false;
};

struct Facts {
    QString cpu;                     // the processor's name
    int threads = 0;
    double memoryGb = 0.0;
    std::vector<Adapter> adapters;
    OpenGl gl;
    QStringList screens;             // "1920 × 1080 @ 144 Hz, 125 %"
    QString date;
};

OpenGl probeOpenGl();                // (GUI thread; after QApplication)
QString cpuName();
double memoryGb();
std::vector<Adapter> adapters();
Facts detect();
QStringList summaryLines(const Facts &f);   // one line each (loading screen, the dialog, the log)

bool isSoftwareRenderer(const QString &renderer);
QString vendorOf(const QString &text);    // nvidia, amd, intel, other (from a card's or a renderer's name)
// a stronger graphics card than the one OpenGL runs on (a laptop whose program got the power-saving card), or none
const Adapter *strongerThanOpenGl(const Facts &f);

// Windows: ask for the high-performance card for this exe the way Settings → Display → Graphics does (HKCU
// …\DirectX\UserGpuPreferences, "GpuPreference=2;"; no administrator rights; from the next start). Returns false +
// why when it cannot (not Windows, the registry refused).
bool askWindowsForStrongCard(QString *message);
QString mergePreference(const QString &old);   // the registry text with GpuPreference=2 (other entries kept)

}  // namespace flowy::hardware
