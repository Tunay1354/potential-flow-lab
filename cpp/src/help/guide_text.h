// guide_text.h — the text of Help → User guide (help/user_guide): one chapter per part of the program, plain HTML
// (what QTextBrowser shows; 1.x app/user_guide_text.py brought up to 2.0). In a chapter {keys} becomes the table of
// the keyboard shortcuts as they are set now, {app} the program's name.
//
// Keep it true to the program: when a feature changes, change its chapter here too. (The beaver's chapter comes back
// with the beaver, V2-21 / V2-22; "Your computer…" with V2-20.)
#pragma once

#include <vector>

namespace flowy::help {

struct Chapter {
    const char *key, *title, *html;
};

const std::vector<Chapter> &chapters();

}  // namespace flowy::help
