// lines.h — what the beaver says (1.x app/beaver/lines.py + faq.py; the words live in cpp/data/beaver_lines.json,
// written by cpp/tools/gen_beaver_lines.py from the Python files while 1.x is the source). One key per situation, many
// lines per key; pick() takes a random line of a key, never one of the last few said for that key, so the jokes do not
// repeat quickly.
//
// priority: 2 = an event he must tell (waits until the line before it can be read), 1 = normal (skipped if he is still
// talking), 0 = small talk. "{name}" in a line is his name (app_info::MASCOT_NAME); the file's name_lines add the jokes
// that only work with that one name.
#pragma once

#include <QHash>
#include <QString>
#include <QStringList>

#include <optional>
#include <random>
#include <utility>
#include <vector>

namespace flowy::beaver {

struct Words {
    QHash<QString, QStringList> lines;
    QHash<QString, int> priority;
    QHash<QString, double> remarkChance;     // a remark on what the user does is only a "maybe" (Beaver::remark)
    double remarkGapS = 20.0;                // … and at most one every this many seconds
    QStringList menu;                        // his menu (a click on him)
    std::vector<std::pair<QString, QString>> faq;   // questions & answers
};

const Words &words();                       // (loaded once from the program's resources)
QString name();                             // his name

class Picker {
public:
    // memory: how many of a key's last lines are never picked again — half of its lines (at least 3, never all)
    explicit Picker(std::optional<unsigned> seed = std::nullopt, int memory = -1);
    QString pick(const QString &key, int n = -1);   // n: the number put in for "{n}" (−1: none)
    double uniform();                       // a random number in [0, 1) (remarks' chances, hellos)
    std::mt19937 &rng() { return rng_; }

private:
    std::mt19937 rng_;
    QHash<QString, QStringList> recent_;
    int memory_;
};

}  // namespace flowy::beaver
