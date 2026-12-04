// app_settings.h — the program's settings (QSettings: Windows registry …\IZTECH\<app_info::SETTINGS_NAME>). The tests
// set FLOWY_SETTINGS_NAME to a name of their own, so they never change the settings of the program he uses.
#pragma once

#include "app_info.h"

#include <QSettings>

namespace flowy {

inline QSettings appSettings() {
    const QByteArray name = qgetenv("FLOWY_SETTINGS_NAME");
    return QSettings(QString::fromUtf8(app_info::ORGANIZATION),
                     name.isEmpty() ? QString::fromUtf8(app_info::SETTINGS_NAME) : QString::fromUtf8(name));
}

}  // namespace flowy
