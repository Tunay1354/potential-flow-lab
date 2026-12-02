// system_info.h — what the program runs on: compiler, build type, Qt, processor threads, screen.
// (The graphics card is only known once OpenGL is up: render/gl_test_view.h reports it.)
#pragma once

#include <QString>
#include <QStringList>

namespace flowy {

QString compilerName();          // "MSVC 19.44", "GCC 13.3", "Clang 18.1"
QString buildType();             // "RelWithDebInfo", "Release", "Debug" (from CMake)
QString qtVersions();            // "6.12.1" or "6.12.1 (built with 6.12.0)"
int computeThreads();            // hardware threads
QString screenSummary();         // "1536 × 864 @ 144 Hz, 125 %"

}  // namespace flowy
