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
inline constexpr const char *STAGE = "V2-02 C++ skeleton";        // shown in the window while 2.0 is built

}  // namespace flowy::app_info
