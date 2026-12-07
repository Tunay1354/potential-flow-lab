#include "app/settings_from_1x.h"

#include "app_settings.h"

#include <QDateTime>

namespace flowy::settings {

namespace {
const char *const GROUPS[] = {"shortcuts", "export"};
// (the beaver: only whether he was switched off — 2.0 greets and offers its tour as a new program)
const char *const KEYS[] = {"recent_files", "last_folder", "surface/rho", "plot/live_drag", "beaver/enabled"};
const char *const ONE_X_NAME = "Flowy";          // 1.x: QSettings(ORGANIZATION, app_info.APP_NAME)
}  // namespace

QStringList copyFrom1x(QSettings &from, QSettings &to) {
    QStringList wanted;
    for (const char *k : KEYS)
        if (from.contains(QLatin1String(k)))
            wanted << QLatin1String(k);
    for (const char *g : GROUPS) {
        from.beginGroup(QLatin1String(g));
        for (const QString &k : from.allKeys())
            wanted << QLatin1String(g) + QLatin1Char('/') + k;
        from.endGroup();
    }
    QStringList copied;
    for (const QString &k : wanted) {
        if (to.contains(k))
            continue;
        to.setValue(k, from.value(k));
        copied << k;
    }
    return copied;
}

QStringList copyFrom1xOnce() {
    if (!qgetenv("FLOWY_SETTINGS_NAME").isEmpty())
        return {};
    QSettings to = appSettings();
    if (to.contains(QLatin1String(COPIED_KEY)))
        return {};
    QSettings from(QString::fromUtf8(app_info::ORGANIZATION), QString::fromUtf8(ONE_X_NAME));
    const QStringList copied = copyFrom1x(from, to);
    to.setValue(QLatin1String(COPIED_KEY), QDateTime::currentDateTime().toString(Qt::ISODate));
    return copied;
}

}  // namespace flowy::settings
