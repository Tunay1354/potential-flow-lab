// app_info.h — the program's identity in one place (the C++ twin of app_info.py).
// Renaming the program or the beaver = changing it here (and, until V2-26, in app_info.py too: the test
// tests/test_cpp_skeleton.py checks that both say the same).
#pragma once

namespace flowy::app_info {

inline constexpr const char *APP_NAME = "Flowy";
inline constexpr const char *APP_SUBTITLE = "2D Potential Flow";   // the line under the name
inline constexpr const char *APP_VERSION = "2.0.0-dev";            // 2.0.0 at V2-25
inline constexpr const char *ORGANIZATION = "IZTECH";
inline constexpr const char *MASCOT_NAME = "Psi";                  // the beaver (a placeholder name)
inline constexpr const char *STAGE = "V2-22a lines into a channel's slow ends";  // shown in the window while 2.0 is built
// 2.0's settings (QSettings: Windows registry …\IZTECH\<this>) and data folder: its own, never 1.x's (his choice,
// V2-19; 1.x's are copied once at the first start: app/settings_from_1x). "Flowy 2" from V2-25 on; the development
// program keeps apart from the released one
inline constexpr const char *SETTINGS_NAME = "Flowy 2 (development)";

}  // namespace flowy::app_info
