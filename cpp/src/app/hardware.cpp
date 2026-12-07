#include "app/hardware.h"

#include "system_info.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QOffscreenSurface>
#include <QOpenGLContext>
#include <QOpenGLFunctions>
#include <QScreen>
#include <QSurfaceFormat>
#include <QSysInfo>

#include <cmath>
#include <thread>

#ifdef Q_OS_WIN
#include <windows.h>
#include <dxgi.h>
#else
#include <sys/sysinfo.h>
#endif

namespace flowy::hardware {

bool isSoftwareRenderer(const QString &renderer) {
    const QString r = renderer.toLower();
    for (const char *s : {"llvmpipe", "softpipe", "software", "microsoft basic render", "swiftshader", "gdi generic"})
        if (r.contains(QLatin1String(s)))
            return true;
    return false;
}

OpenGl probeOpenGl() {
    OpenGl out;
    QOpenGLContext ctx;
    ctx.setFormat(QSurfaceFormat::defaultFormat());
    if (!ctx.create()) {
        out.error = QStringLiteral("no OpenGL context could be made");
        return out;
    }
    QOffscreenSurface surface;
    surface.setFormat(ctx.format());
    surface.create();
    if (!ctx.makeCurrent(&surface)) {
        out.error = QStringLiteral("the OpenGL context could not be used");
        return out;
    }
    QOpenGLFunctions *f = ctx.functions();
    auto str = [f](GLenum e) {
        const GLubyte *s = f->glGetString(e);
        return s ? QString::fromLatin1(reinterpret_cast<const char *>(s)) : QString();
    };
    out.vendor = str(GL_VENDOR);
    out.renderer = str(GL_RENDERER);
    out.version = str(GL_VERSION);
    out.major = ctx.format().majorVersion();
    out.minor = ctx.format().minorVersion();
    out.software = isSoftwareRenderer(out.renderer);
    out.ok = out.major > 3 || (out.major == 3 && out.minor >= 3);
    if (!out.ok)
        out.error = QStringLiteral("OpenGL %1.%2: 3.3 or newer is needed").arg(out.major).arg(out.minor);
    ctx.doneCurrent();
    return out;
}

QString cpuName() {
#ifdef Q_OS_WIN
    wchar_t buf[256] = {};
    DWORD size = sizeof(buf);
    if (RegGetValueW(HKEY_LOCAL_MACHINE, L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0", L"ProcessorNameString",
                     RRF_RT_REG_SZ, nullptr, buf, &size) == ERROR_SUCCESS)
        return QString::fromWCharArray(buf).simplified();
#else
    QFile f(QStringLiteral("/proc/cpuinfo"));
    if (f.open(QIODevice::ReadOnly))
        for (const QByteArray &line : f.readAll().split('\n'))
            if (line.startsWith("model name")) {
                const int i = int(line.indexOf(':'));
                if (i > 0)
                    return QString::fromUtf8(line.mid(i + 1)).simplified();
            }
#endif
    return QSysInfo::currentCpuArchitecture();
}

double memoryGb() {
#ifdef Q_OS_WIN
    MEMORYSTATUSEX m{};
    m.dwLength = sizeof(m);
    if (GlobalMemoryStatusEx(&m))
        return double(m.ullTotalPhys) / (1024.0 * 1024.0 * 1024.0);
#else
    struct sysinfo s {};
    if (sysinfo(&s) == 0)
        return double(s.totalram) * double(s.mem_unit) / (1024.0 * 1024.0 * 1024.0);
#endif
    return 0.0;
}

std::vector<Adapter> adapters() {
    std::vector<Adapter> out;
#ifdef Q_OS_WIN
    IDXGIFactory1 *factory = nullptr;
    if (FAILED(CreateDXGIFactory1(__uuidof(IDXGIFactory1), reinterpret_cast<void **>(&factory))) || !factory)
        return out;
    IDXGIAdapter1 *a = nullptr;
    for (UINT i = 0; factory->EnumAdapters1(i, &a) != DXGI_ERROR_NOT_FOUND; ++i) {
        DXGI_ADAPTER_DESC1 d{};
        if (SUCCEEDED(a->GetDesc1(&d))) {
            Adapter ad;
            ad.name = QString::fromWCharArray(d.Description).simplified();
            ad.memoryGb = double(d.DedicatedVideoMemory) / (1024.0 * 1024.0 * 1024.0);
            ad.software = (d.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) != 0;
            bool seen = false;
            for (const Adapter &o : out)
                seen = seen || o.name == ad.name;
            if (!seen)
                out.push_back(ad);
        }
        a->Release();
    }
    factory->Release();
#endif
    return out;
}

Facts detect() {
    Facts f;
    f.cpu = cpuName();
    f.threads = computeThreads();
    f.memoryGb = memoryGb();
    f.adapters = adapters();
    f.gl = probeOpenGl();
    for (QScreen *s : QGuiApplication::screens()) {
        const QSize px = s->size() * s->devicePixelRatio();
        f.screens << QStringLiteral("%1 × %2 @ %3 Hz, %4 %")
                         .arg(px.width())
                         .arg(px.height())
                         .arg(qRound(s->refreshRate()))
                         .arg(qRound(100 * s->devicePixelRatio()));
    }
    f.date = QDateTime::currentDateTime().toString(QStringLiteral("d MMM yyyy, HH:mm"));
    return f;
}

QString vendorOf(const QString &text) {
    const QString t = text.toLower();
    if (t.contains(QLatin1String("nvidia")) || t.contains(QLatin1String("geforce")) || t.contains(QLatin1String("quadro")))
        return QStringLiteral("nvidia");
    if (t.contains(QLatin1String("amd")) || t.contains(QLatin1String("radeon")) || t.contains(QLatin1String("ati ")))
        return QStringLiteral("amd");
    if (t.contains(QLatin1String("intel")))
        return QStringLiteral("intel");
    return QStringLiteral("other");
}

const Adapter *strongerThanOpenGl(const Facts &f) {
    // the NVIDIA / AMD card with the most memory of its own (≥ 1 GB) while OpenGL runs on another maker's card or on
    // no card at all (a laptop whose program got the power-saving Intel graphics)
    const Adapter *best = nullptr;
    for (const Adapter &a : f.adapters) {
        const QString v = vendorOf(a.name);
        if (a.software || a.memoryGb < 1.0 || (v != QLatin1String("nvidia") && v != QLatin1String("amd")))
            continue;
        if (!best || a.memoryGb > best->memoryGb)
            best = &a;
    }
    if (!best)
        return nullptr;
    const QString drawing = vendorOf(f.gl.vendor + QLatin1Char(' ') + f.gl.renderer);
    return f.gl.software || drawing != vendorOf(best->name) ? best : nullptr;
}

QStringList summaryLines(const Facts &f) {
    QStringList out;
    out << QStringLiteral("Processor: %1, %2 threads").arg(f.cpu).arg(f.threads);
    if (f.memoryGb > 0)
        out << QStringLiteral("Memory: %1 GB").arg(std::round(f.memoryGb));
    for (const Adapter &a : f.adapters)
        out << QStringLiteral("Graphics card: %1%2").arg(a.name, a.memoryGb >= 0.5 ? QStringLiteral(" (%1 GB)").arg(
                                                                   std::round(a.memoryGb * 10) / 10)
                                                                             : QString());
    if (f.gl.ok)
        out << QStringLiteral("OpenGL %1.%2: %3%4").arg(f.gl.major).arg(f.gl.minor).arg(f.gl.renderer,
                                                                                     f.gl.software ? QStringLiteral(
                                                                                         " (no graphics card)")
                                                                                                   : QString());
    else
        out << QStringLiteral("OpenGL: %1").arg(f.gl.error);
    for (const QString &s : f.screens)
        out << QStringLiteral("Screen: ") + s;
    return out;
}

QString mergePreference(const QString &old) {
    QStringList out;
    bool done = false;
    for (const QString &part : old.split(QLatin1Char(';'), Qt::SkipEmptyParts)) {
        const QString key = part.section(QLatin1Char('='), 0, 0).trimmed();
        if (key.compare(QLatin1String("GpuPreference"), Qt::CaseInsensitive) == 0) {
            if (!done)
                out << QStringLiteral("GpuPreference=2");
            done = true;
        } else if (!part.trimmed().isEmpty()) {
            out << part.trimmed();
        }
    }
    if (!done)
        out.prepend(QStringLiteral("GpuPreference=2"));
    return out.join(QLatin1Char(';')) + QLatin1Char(';');
}

bool askWindowsForStrongCard(QString *message) {
#ifdef Q_OS_WIN
    const std::wstring key = L"Software\\Microsoft\\DirectX\\UserGpuPreferences";
    const std::wstring exe = QDir::toNativeSeparators(QCoreApplication::applicationFilePath()).toStdWString();
    HKEY k = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, key.c_str(), 0, nullptr, 0, KEY_READ | KEY_WRITE, nullptr, &k, nullptr) !=
        ERROR_SUCCESS) {
        if (message)
            *message = QStringLiteral("Windows did not accept the setting.");
        return false;
    }
    wchar_t buf[512] = {};
    DWORD size = sizeof(buf);
    QString old;
    if (RegGetValueW(k, nullptr, exe.c_str(), RRF_RT_REG_SZ, nullptr, buf, &size) == ERROR_SUCCESS)
        old = QString::fromWCharArray(buf);
    const std::wstring value = mergePreference(old).toStdWString();
    const LONG r = RegSetValueExW(k, exe.c_str(), 0, REG_SZ, reinterpret_cast<const BYTE *>(value.c_str()),
                                  DWORD((value.size() + 1) * sizeof(wchar_t)));
    RegCloseKey(k);
    if (message)
        *message = r == ERROR_SUCCESS ? QStringLiteral("Windows will give the program the high-performance graphics card "
                                                       "from its next start.")
                                      : QStringLiteral("Windows did not accept the setting.");
    return r == ERROR_SUCCESS;
#else
    if (message)
        *message = QStringLiteral("Only Windows lets a program choose its graphics card this way.");
    return false;
#endif
}

}  // namespace flowy::hardware
