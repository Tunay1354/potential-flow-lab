#include "beaver/lines.h"

#include "app_info.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <algorithm>

namespace flowy::beaver {

namespace {
Words load() {
    Words w;
    QFile f(QStringLiteral(":/beaver/beaver_lines.json"));
    if (!f.open(QIODevice::ReadOnly))
        return w;
    const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
    const QJsonObject lines = o.value(QStringLiteral("lines")).toObject();
    for (auto it = lines.begin(); it != lines.end(); ++it) {
        QStringList l;
        for (const QJsonValue &v : it.value().toArray())
            l.append(v.toString());
        w.lines.insert(it.key(), l);
    }
    // the jokes that only work with his name
    const QJsonObject extra = o.value(QStringLiteral("name_lines")).toObject().value(name()).toObject();
    for (auto it = extra.begin(); it != extra.end(); ++it)
        for (const QJsonValue &v : it.value().toArray())
            w.lines[it.key()].append(v.toString());
    const QJsonObject prio = o.value(QStringLiteral("priority")).toObject();
    for (auto it = prio.begin(); it != prio.end(); ++it)
        w.priority.insert(it.key(), it.value().toInt());
    const QJsonObject chance = o.value(QStringLiteral("remark_chance")).toObject();
    for (auto it = chance.begin(); it != chance.end(); ++it)
        w.remarkChance.insert(it.key(), it.value().toDouble());
    w.remarkGapS = o.value(QStringLiteral("remark_gap_s")).toDouble(20.0);
    for (const QJsonValue &v : o.value(QStringLiteral("menu")).toArray())
        w.menu.append(v.toString());
    for (const QJsonValue &v : o.value(QStringLiteral("faq")).toArray()) {
        const QJsonArray qa = v.toArray();
        w.faq.emplace_back(qa.at(0).toString(), qa.at(1).toString());
    }
    return w;
}
}  // namespace

const Words &words() {
    static const Words w = load();
    return w;
}

QString name() { return QString::fromUtf8(app_info::MASCOT_NAME); }

Picker::Picker(std::optional<unsigned> seed, int memory)
    : rng_(seed ? *seed : std::random_device{}()), memory_(memory) {}

double Picker::uniform() { return std::uniform_real_distribution<double>(0.0, 1.0)(rng_); }

QString Picker::pick(const QString &key, int n) {
    const QStringList options = words().lines.value(key);
    if (options.isEmpty())
        return QString();
    QStringList &recent = recent_[key];
    QStringList choices;
    for (const QString &o : options)
        if (!recent.contains(o))
            choices.append(o);
    if (choices.isEmpty())
        choices = options;
    const QString line = choices.at(int(std::uniform_int_distribution<int>(0, int(choices.size()) - 1)(rng_)));
    recent.append(line);
    const int keep = memory_ >= 0 ? memory_ : std::max(3, int(options.size()) / 2);
    const int k = std::min(keep, std::max(1, int(options.size()) - 1));
    while (recent.size() > k)
        recent.removeFirst();
    QString out = line;
    out.replace(QStringLiteral("{name}"), name());
    if (n >= 0)
        out.replace(QStringLiteral("{n}"), QString::number(n));
    return out;
}

}  // namespace flowy::beaver
