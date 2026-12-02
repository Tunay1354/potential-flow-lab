#include "system_info.h"

#include <QGuiApplication>
#include <QScreen>
#include <QtGlobal>

#include <thread>

#ifndef FLOWY_BUILD_TYPE
#define FLOWY_BUILD_TYPE "unknown"
#endif

namespace flowy {

QString compilerName() {
#if defined(_MSC_VER) && !defined(__clang__)
    return QStringLiteral("MSVC %1.%2").arg(_MSC_VER / 100).arg(_MSC_VER % 100);
#elif defined(__clang__)
    return QStringLiteral("Clang %1.%2").arg(__clang_major__).arg(__clang_minor__);
#elif defined(__GNUC__)
    return QStringLiteral("GCC %1.%2").arg(__GNUC__).arg(__GNUC_MINOR__);
#else
    return QStringLiteral("unknown compiler");
#endif
}

QString buildType() {
    return QStringLiteral(FLOWY_BUILD_TYPE);
}

QString qtVersions() {
    const QString runtime = QString::fromLatin1(qVersion());
    const QString built = QStringLiteral(QT_VERSION_STR);
    return runtime == built ? runtime : QStringLiteral("%1 (built with %2)").arg(runtime, built);
}

int computeThreads() {
    const unsigned n = std::thread::hardware_concurrency();
    return n == 0 ? 1 : int(n);
}

QString screenSummary() {
    const QScreen *s = QGuiApplication::primaryScreen();
    if (!s)
        return QStringLiteral("no screen");
    const QSize size = s->size();
    return QStringLiteral("%1 × %2 @ %3 Hz, %4 %")
        .arg(size.width())
        .arg(size.height())
        .arg(qRound(s->refreshRate()))
        .arg(qRound(100.0 * s->devicePixelRatio()));
}

}  // namespace flowy
