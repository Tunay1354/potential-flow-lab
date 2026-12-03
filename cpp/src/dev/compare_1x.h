// compare_1x.h — while 2.0 is ported: the C++ results compared with 1.x's golden data (cpp/tests/golden, made by
// cpp/tools/make_golden.py). Used by the tests and by Help → Compare with 1.x in the development program.
#pragma once

#include <string>
#include <vector>

namespace flowy::dev {

struct Comparison {
    std::string what;            // "Velocity and potential at sample points" …
    int checked = 0;
    int failed = 0;
    std::string note;            // e.g. the largest difference
    std::vector<std::string> failures;   // the first few, for the report
    bool ok() const { return failed == 0 && checked > 0; }
};

struct Report {
    std::vector<Comparison> parts;
    std::string error;           // golden data missing / unreadable
    bool ok() const;
    std::string text() const;    // a readable summary (dialog, log)
    std::string oneLine() const; // "3408 values, 120 messages, 75 files: all match 1.x"
};

std::string repoDir();            // the repository folder this program was built from (UTF-8)
Report compareWith1x();           // V2-03: fields, scene check, scene files; V2-04: axes, Fit, walls

}  // namespace flowy::dev
