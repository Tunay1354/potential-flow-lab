// app_settings.h — the program's settings (QSettings: Windows registry …\IZTECH\<app_info::SETTINGS_NAME>) and its data
// folder (Windows %LOCALAPPDATA%\IZTECH\<SETTINGS_NAME>\…: the log, recovery copies). The tests set FLOWY_SETTINGS_NAME
// to a name of their own, so they never change the settings or the files of the program he uses.
#pragma once

#include "app_info.h"

#include <QDir>
#include <QSettings>
#include <QStandardPaths>

namespace flowy {

inline QString settingsName() {
    const QByteArray name = qgetenv("FLOWY_SETTINGS_NAME");
    return name.isEmpty() ? QString::fromUtf8(app_info::SETTINGS_NAME) : QString::fromUtf8(name);
}

inline QSettings appSettings() {
    return QSettings(QString::fromUtf8(app_info::ORGANIZATION), settingsName());
}

// a folder of the program's data (made if missing): e.g. dataFolder("logs"), dataFolder("recovery")
inline QString dataFolder(const QString &sub = QString()) {
    QString base = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    if (base.isEmpty())
        base = QDir::homePath();
    const QString path = QDir(base).filePath(QString::fromUtf8(app_info::ORGANIZATION) + QLatin1Char('/') +
                                             settingsName() + (sub.isEmpty() ? QString() : QLatin1Char('/') + sub));
    QDir().mkpath(path);
    return path;
}

}  // namespace flowy
