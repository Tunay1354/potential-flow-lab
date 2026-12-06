#include "export/data_tables.h"

#include "physics/field.h"
#include "physics/images.h"

#include <QFile>
#include <QFileInfo>

#include <algorithm>
#include <charconv>
#include <cstdio>
#include <cmath>
#include <stdexcept>

namespace flowy::exporting {

using physics::cplx;

const std::vector<DataSet> &dataSets() {
    static const std::vector<DataSet> d{{"elements", "Elements (parameters)"},
                                        {"stagnation", "Stagnation points"},
                                        {"streamlines", "Streamlines in view (x, y of every point)"},
                                        {"field", "Velocity field on a grid (u, v, |V|, Cp, φ, ψ)"},
                                        {"surface", "Surface pressure (Cp along body surfaces and walls)"}};
    return d;
}

QString pyNumber(double v) {
    // Python's repr(round(v, 10)): the shortest digits that read back the same number; fixed between 1e-4 and 1e16,
    // else d.ddde±XX
    if (!std::isfinite(v))
        return {};
    // (round to 10 decimals; beyond 1e5 a double has no 10 decimals to round: the value itself)
    const double x = std::abs(v) >= 1e5 ? v : std::round(v * 1e10) / 1e10;
    char buf[64];
    const auto res = std::to_chars(buf, buf + sizeof(buf), x, std::chars_format::scientific);
    std::string s(buf, res.ptr);                 // "-1.2345e-05"
    const bool neg = !s.empty() && s[0] == '-';
    if (neg)
        s.erase(0, 1);
    const size_t e = s.find('e');
    std::string mant = s.substr(0, e);
    const int exp = std::stoi(s.substr(e + 1));
    std::string digits;
    for (char c : mant)
        if (c != '.')
            digits += c;
    std::string out;
    if (x == 0.0) {
        out = "0.0";
    } else if (exp >= -4 && exp < 16) {
        if (exp >= 0) {
            if (int(digits.size()) <= exp + 1)
                out = digits + std::string(size_t(exp + 1 - int(digits.size())), '0') + ".0";
            else
                out = digits.substr(0, size_t(exp + 1)) + "." + digits.substr(size_t(exp + 1));
        } else {
            out = "0." + std::string(size_t(-exp - 1), '0') + digits;
        }
    } else {
        out = digits.substr(0, 1);
        if (digits.size() > 1)
            out += "." + digits.substr(1);
        char ebuf[16];
        std::snprintf(ebuf, sizeof(ebuf), "e%c%02d", exp < 0 ? '-' : '+', std::abs(exp));
        out += ebuf;
    }
    return QString::fromStdString((neg ? "-" : "") + out);
}

namespace {
QString text(const std::string &s) { return QString::fromStdString(s); }
}  // namespace

Table elementTable(const physics::Scene &elements) {
    // wide: one row per element, one column per parameter name (empty if the element has no such parameter)
    std::vector<std::string> keys;
    for (const physics::Element &e : elements)
        for (const physics::ParamSpec &p : e.info().params)
            if (std::find(keys.begin(), keys.end(), p.key) == keys.end())
                keys.emplace_back(p.key);
    Table t;
    t.header = {QStringLiteral("index"), QStringLiteral("type"), QStringLiteral("enabled")};
    for (const std::string &k : keys)
        t.header << text(k);
    t.header << QStringLiteral("summary");
    int i = 0;
    for (const physics::Element &e : elements) {
        QStringList row{QString::number(++i), QString::fromLatin1(e.info().key), QString::number(int(e.enabled))};
        for (const std::string &k : keys) {
            const auto &ps = e.info().params;
            const auto it = std::find_if(ps.begin(), ps.end(), [&](const physics::ParamSpec &p) { return k == p.key; });
            if (it == ps.end())
                row << QString();
            else if (!it->choices.empty())
                row << QString::number(int(std::lround(e.get(k))));   // (an index: an int in 1.x)
            else
                row << pyNumber(e.get(k));
        }
        row << text(physics::summary(e));
        t.rows.push_back(row);
    }
    return t;
}

Table stagnationTable(const std::vector<physics::StagnationPoint> &points) {
    Table t;
    t.header = {QStringLiteral("index"), QStringLiteral("x [m]"), QStringLiteral("y [m]"), QStringLiteral("kind"),
                QStringLiteral("description")};
    int i = 0;
    for (const physics::StagnationPoint &p : points) {
        const double x = std::round(p.z.real() * 1e4) / 1e4 + 0.0, y = std::round(p.z.imag() * 1e4) / 1e4 + 0.0;
        t.rows.push_back({QString::number(++i), pyNumber(p.z.real()), pyNumber(p.z.imag()),
                          QString::fromLatin1(physics::stagnationKindName(p.kind)),
                          QStringLiteral("Stagnation point (%1, %2), %3")
                              .arg(x, 0, 'f', 4).arg(y, 0, 'f', 4)
                              .arg(QString::fromUtf8(physics::stagnationWhere(p.kind)))});
    }
    return t;
}

Table streamlineTable(const std::vector<std::vector<cplx>> &lines, const plot::Rect &view) {
    Table t;
    t.header = {QStringLiteral("line"), QStringLiteral("point"), QStringLiteral("x [m]"), QStringLiteral("y [m]")};
    int n = 0;
    for (const auto &ln : lines) {
        bool in = false;
        for (const cplx &z : ln)
            in = in || (z.real() >= view.x0 && z.real() <= view.x1 && z.imag() >= view.y0 && z.imag() <= view.y1);
        if (!in)
            continue;
        ++n;
        int k = 0;
        for (const cplx &z : ln) {
            ++k;
            if (std::isfinite(z.real()) && std::isfinite(z.imag()))
                t.rows.push_back({QString::number(n), QString::number(k), pyNumber(z.real()), pyNumber(z.imag())});
        }
    }
    return t;
}

Table fieldTable(const physics::Scene &elements, const plot::Rect &view, int nx, std::optional<double> vRef) {
    nx = std::max(2, nx);
    const int ny = std::max(2, int(std::lround((nx - 1) * view.height() / view.width())) + 1);
    const physics::Scene active = physics::activeElements(elements);
    const physics::ImageSystem system = physics::buildImageSystem(active);
    const std::vector<cplx> sing = physics::singularPoints(elements);
    const double radius = 1e-9 * view.width();
    if (!vRef)
        vRef = physics::referenceSpeed(elements);
    Table t;
    t.header = {QStringLiteral("x [m]"), QStringLiteral("y [m]"), QStringLiteral("u [m/s]"), QStringLiteral("v [m/s]"),
                QStringLiteral("|V| [m/s]"), QStringLiteral("Cp"), QStringLiteral("phi [m2/s]"),
                QStringLiteral("psi [m2/s]")};
    t.rows.resize(size_t(nx) * size_t(ny));
    auto lin = [](double a, double b, int n, int i) { return n == 1 ? a : a + (b - a) * i / (n - 1); };
    for (int j = 0; j < ny; ++j)
        for (int i = 0; i < nx; ++i) {
            const double x = i == nx - 1 ? view.x1 : lin(view.x0, view.x1, nx, i);
            const double y = j == ny - 1 ? view.y1 : lin(view.y0, view.y1, ny, j);
            const cplx z(x, y);
            bool bad = !physics::inFluid(elements, z);
            for (const cplx &s : sing)
                bad = bad || std::abs(z - s) < radius;
            double u = NAN, v = NAN, sp = NAN, cp = NAN, phi = NAN, psi = NAN;
            if (!bad) {
                const cplx w = system.flows.empty() ? cplx(0, 0) : physics::complexVelocity(system, z);
                const cplx F = system.flows.empty() ? cplx(0, 0) : physics::complexPotential(system, z);
                u = w.real();
                v = -w.imag();
                if (std::isfinite(u) && std::isfinite(v)) {
                    sp = std::hypot(u, v);
                    cp = vRef ? 1.0 - (sp / *vRef) * (sp / *vRef) : NAN;
                    phi = F.real();
                    psi = F.imag();
                } else {
                    u = v = NAN;
                }
            }
            t.rows[size_t(j) * size_t(nx) + size_t(i)] = {pyNumber(x), pyNumber(y), pyNumber(u), pyNumber(v),
                                                          pyNumber(sp), pyNumber(cp), pyNumber(phi), pyNumber(psi)};
        }
    return t;
}

Table surfaceTable(const physics::Scene &elements, const std::vector<physics::Surface> &surfaces,
                   std::optional<double> vRef) {
    if (!vRef)
        vRef = physics::referenceSpeed(elements);
    const double alpha = physics::freeStreamAngle(elements);
    Table t;
    t.header = {QStringLiteral("surface"), QStringLiteral("kind"), QStringLiteral("closed"), QStringLiteral("point"),
                QStringLiteral("x [m]"), QStringLiteral("y [m]"), QStringLiteral("s [m]"), QStringLiteral("theta [deg]"),
                QStringLiteral("x along flow [m]"), QStringLiteral("u [m/s]"), QStringLiteral("v [m/s]"),
                QStringLiteral("|V| [m/s]"), QStringLiteral("Cp")};
    for (const physics::Surface &raw : surfaces) {
        const physics::Surface srf = physics::rotateToTheta0(raw, alpha);
        const std::vector<double> cp = srf.cp(vRef);
        const std::vector<double> th = srf.closed ? srf.theta(alpha) : std::vector<double>(srf.z.size(), NAN);
        const std::vector<double> xf = srf.kind == "body" ? srf.alongFlow(alpha) : std::vector<double>(srf.z.size(), NAN);
        for (size_t k = 0; k < srf.z.size(); ++k)
            t.rows.push_back({text(srf.name), text(srf.kind), QString::number(int(srf.closed)), QString::number(k + 1),
                              pyNumber(srf.z[k].real()), pyNumber(srf.z[k].imag()), pyNumber(srf.s[k]), pyNumber(th[k]),
                              pyNumber(xf[k]), pyNumber(srf.vel[k].real()), pyNumber(srf.vel[k].imag()),
                              pyNumber(std::abs(srf.vel[k])), pyNumber(cp[k])});
    }
    return t;
}

bool writeCsv(const QString &path, const Table &t, QChar separator, QString *error) {
    // as Python's csv.writer: a field with the separator, a quote or a line break is quoted ("" inside)
    auto cell = [separator](QString v) {
        if (separator == QLatin1Char(';') && !v.isEmpty() && QStringLiteral("-0123456789").contains(v[0])) {
            bool number = false;
            v.toDouble(&number);
            if (number)
                v.replace(QLatin1Char('.'), QLatin1Char(','));
        }
        if (v.contains(separator) || v.contains(QLatin1Char('"')) || v.contains(QLatin1Char('\n')) ||
            v.contains(QLatin1Char('\r'))) {
            v.replace(QStringLiteral("\""), QStringLiteral("\"\""));
            v = QLatin1Char('"') + v + QLatin1Char('"');
        }
        return v;
    };
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        if (error)
            *error = f.errorString();
        return false;
    }
    QByteArray out("\xEF\xBB\xBF");               // (the BOM: Excel reads UTF-8)
    auto line = [&](const QStringList &cells) {
        QStringList c;
        for (const QString &v : cells)
            c << cell(v);
        out += c.join(separator).toUtf8();
        out += "\r\n";                            // (Python's csv.writer)
    };
    line(t.header);
    for (const QStringList &r : t.rows) {
        line(r);
        if (out.size() > (8 << 20)) {
            if (f.write(out) != out.size())
                break;
            out.clear();
        }
    }
    const bool ok = f.write(out) == out.size() && f.flush();
    if (!ok && error)
        *error = f.errorString();
    return ok;
}

QStringList exportData(const QString &path, const QStringList &tables, const DataInputs &in) {
    QStringList chosen;
    for (const DataSet &d : dataSets())
        if (tables.contains(QString::fromLatin1(d.key)))
            chosen << QString::fromLatin1(d.key);
    const QFileInfo fi(path);
    const QString ext = fi.suffix().isEmpty() ? QStringLiteral("csv") : fi.suffix();
    const QString stem = fi.suffix().isEmpty() ? path : path.left(path.size() - ext.size() - 1);
    QStringList written;
    for (const QString &d : chosen) {
        Table t;
        if (d == QLatin1String("elements"))
            t = elementTable(in.elements);
        else if (d == QLatin1String("stagnation"))
            t = stagnationTable(in.stagnation);
        else if (d == QLatin1String("streamlines"))
            t = streamlineTable(in.streamlines, in.view);
        else if (d == QLatin1String("field"))
            t = fieldTable(in.elements, in.view, in.gridNx, in.vRef);
        else {
            std::vector<physics::Surface> s;
            if (in.surfaces) {
                s = *in.surfaces;
            } else {
                s = physics::bodySurfaces(in.elements);
                const auto walls = physics::wallSurfaces(in.elements, {in.view.x0, in.view.x1, in.view.y0, in.view.y1});
                s.insert(s.end(), walls.begin(), walls.end());
            }
            t = surfaceTable(in.elements, s, in.vRef);
        }
        const QString out = chosen.size() == 1 ? stem + QLatin1Char('.') + ext
                                               : stem + QLatin1Char('_') + d + QLatin1Char('.') + ext;
        QString error;
        if (!writeCsv(out, t, in.separator, &error))
            throw std::runtime_error(QStringLiteral("Could not write %1: %2").arg(out, error).toStdString());
        written << out;
    }
    return written;
}

}  // namespace flowy::exporting
