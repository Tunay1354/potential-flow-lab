#include "beaver/art.h"

#include <QHash>
#include <QMutex>

#include <array>
#include <cmath>
#include <numbers>
#include <utility>

namespace flowy::beaver {

namespace {

struct Pivot {
    double x, y;
};
Pivot pivotOf(Kind k) {
    switch (k) {
    case Kind::Front: return {16.0, 17.0};
    case Kind::Side: return {17.0, 18.0};
    case Kind::Swim: return {18.0, 16.0};
    case Kind::Perch: return {16.0, 15.0};
    }
    return {16.0, 17.0};
}

enum class Shape { Ell, Rect, Poly };

// one shape (1.x art.Part): an ellipse (centre, half axes a, b), a rectangle (centre, half sizes) or a polygon; rot in
// degrees; hatch = a second colour in a crossing pattern (the tail); edge = a darker rim where the shape lies over
// earlier ones (an arm in front of the body)
struct Part {
    Shape shape = Shape::Ell;
    char color = 'K';
    double cx = 0, cy = 0, a = 1, b = 1, rot = 0;
    char hatch = 0, edge = 0;
    std::vector<std::pair<double, double>> pts;
};

constexpr double DEG = std::numbers::pi / 180.0;     // (Python's math.radians: x * (pi / 180))

Part ell(char c, double cx, double cy, double a, double b = -1, double rotDeg = 0, char hatch = 0, char edge = 0) {
    Part p;
    p.shape = Shape::Ell, p.color = c;
    p.cx = cx, p.cy = cy, p.a = a, p.b = b < 0 ? a : b, p.rot = rotDeg * DEG, p.hatch = hatch, p.edge = edge;
    return p;
}
Part rect(char c, double cx, double cy, double a, double b, double rotDeg = 0) {
    Part p;
    p.shape = Shape::Rect, p.color = c;
    p.cx = cx, p.cy = cy, p.a = a, p.b = b, p.rot = rotDeg * DEG;
    return p;
}
Part poly(char c, std::vector<std::pair<double, double>> pts) {
    Part p;
    p.shape = Shape::Poly, p.color = c;
    p.pts = std::move(pts);
    return p;
}

bool inside(const Part &p, double x, double y) {
    if (p.shape == Shape::Poly) {
        bool in = false;
        const size_t n = p.pts.size();
        for (size_t i = 0; i < n; ++i) {
            const auto [x1, y1] = p.pts[i];
            const auto [x2, y2] = p.pts[(i + 1) % n];
            if (y1 == y2)
                continue;
            const bool cross = (y1 > y) != (y2 > y);
            const double xi = (x2 - x1) * (y - y1) / (y2 - y1) + x1;
            if (cross && x < xi)
                in = !in;
        }
        return in;
    }
    const double dx = x - p.cx, dy = y - p.cy;
    const double c = std::cos(-p.rot), s = std::sin(-p.rot);
    const double cdx = c * dx, sdy = s * dy, sdx = s * dx, cdy = c * dy;   // (no fused multiply-add: as numpy)
    const double u = cdx - sdy, v = sdx + cdy;
    if (p.shape == Shape::Ell) {
        const double ua = u / p.a, vb = v / p.b;
        const double uu = ua * ua, vv = vb * vb;
        return uu + vv <= 1.0;
    }
    return std::abs(u) <= p.a && std::abs(v) <= p.b;
}

using Parts = std::vector<Part>;

void add(Parts &to, const Parts &more) { to.insert(to.end(), more.begin(), more.end()); }

// ---------------------------------------------------------------------------------------------------- details
Parts eye(double x, double y, Mood mood) {
    switch (mood) {
    case Mood::Happy:                                        // ^ (closed, smiling)
        return {rect('E', x - 1.2, y + 0.3, 0.9, 0.45, 35), rect('E', x + 0.6, y + 0.3, 0.9, 0.45, -35)};
    case Mood::Closed:                                       // blink / asleep
        return {rect('E', x, y + 0.6, 1.6, 0.42)};
    case Mood::Dizzy:                                        // X
        return {rect('E', x, y, 1.9, 0.45, 45), rect('E', x, y, 1.9, 0.45, -45)};
    case Mood::Worried:                                      // wide open, eyebrow up
        return {ell('W', x, y, 2.1, 2.6), ell('E', x, y + 0.4, 1.0), rect('E', x, y - 3.3, 1.6, 0.4, -20)};
    case Mood::Open: break;
    }
    return {ell('E', x, y + 0.3, 1.55, 2.05), ell('W', x - 0.5, y - 0.6, 0.62)};
}

std::pair<double, double> wave(int f) {
    static const std::pair<double, double> w[3] = {{0.0, 0.0}, {1.0, -1.2}, {-0.6, 1.0}};
    return w[((f % 3) + 3) % 3];
}

// Front: a band round the neck, the knot on his right (viewer's left), two ends waving out
Parts bandana(int f, double y) {
    const auto [w0, w1] = wave(f);
    return {ell('R', 16, y, 8.4, 1.9), rect('r', 16, y - 0.7, 6.8, 0.35),
            poly('R', {{9.5, y - 1.2}, {3.0 + w0, y - 4.4 + w1}, {2.0 + w0, y - 2.0 + w1}, {8.5, y + 1.2}}),
            poly('Q', {{9.0, y + 0.2}, {2.6 - w0, y + 2.0 - w1}, {4.0 - w0, y + 4.0 - w1}, {9.8, y + 1.6}}),
            ell('Q', 9.4, y + 0.2, 1.6, 1.5)};
}

// ---------------------------------------------------------------------------------------------------- poses
Parts front(Mood mood, bool armUp, bool tap, int f) {
    Parts p = {ell('T', 24.5, 22, 4.3, 6.5, 25, 't'), ell('D', 11.5, 29.5, 3.0, 1.6), ell('D', 20.5, 29.5, 3.0, 1.6),
               ell('B', 16, 22.5, 8.2, 7.2), ell('L', 16, 23.5, 5.0, 5.0)};
    if (armUp) {
        add(p, {ell('B', 4.5, 17.5, 1.9, 4.2, 55, 0, 'D'), ell('B', 27.5, 17.5, 1.9, 4.2, -55, 0, 'D')});
    } else {
        p.push_back(ell('B', 8.6, 21, 2.1, 3.6, -18, 0, 'D'));
        if (!tap)
            p.push_back(ell('B', 23.4, 21, 2.1, 3.6, 18, 0, 'D'));
    }
    add(p, bandana(f, 18.4));
    add(p, {ell('B', 8.0, 5.0, 2.7), ell('P', 8.0, 5.0, 1.3), ell('B', 24.0, 5.0, 2.7), ell('P', 24.0, 5.0, 1.3),
            ell('B', 16, 11, 9.2, 8.0), ell('L', 16, 14.6, 4.6, 3.4), ell('P', 9.6, 13.6, 1.3, 0.9),
            ell('P', 22.4, 13.6, 1.3, 0.9)});
    add(p, eye(12.4, 10.0, mood));
    add(p, eye(19.6, 10.0, mood));
    p.push_back(ell('N', 16, 12.9, 1.7, 1.15));
    if (mood == Mood::Worried)
        p.push_back(ell('K', 16, 16.6, 1.0, 1.1));                       // "o" mouth
    else
        add(p, {rect('W', 16, 16.9, 1.25, 1.25), rect('K', 16, 16.9, 0.18, 1.25)});
    if (tap)                                                              // a paw pressed on the glass
        add(p, {ell('B', 24.5, 17.0, 2.6, 3.4, -15, 0, 'D'), ell('P', 24.6, 16.2, 1.2, 1.0), ell('P', 23.2, 14.2, 0.45),
                ell('P', 24.7, 13.8, 0.45), ell('P', 26.1, 14.4, 0.45)});
    return p;
}

// standing, facing right (walking: step −1 / 0 / 1); the bandana knotted at the back, ends blowing back
Parts side(Mood mood, int f, int step) {
    const auto [w0, w1] = wave(f);
    const double st = step;
    Parts p = {ell('T', 5.5, 27.6, 6.8, 2.5, 8, 't'),
               ell('D', 13.0 - 1.6 * st, 30.6, 3.6, 1.5),
               ell('D', 21.5 + 1.6 * st, 30.8, 2.6, 1.3),
               ell('B', 15.5, 23.5 - 0.5 * std::abs(step), 8.6, 7.6),
               ell('L', 20.0, 25.0, 3.6, 5.2, -8),
               ell('B', 17.2, 7.4, 2.4),
               ell('P', 17.3, 7.5, 1.1),
               ell('B', 20.8, 13.4, 7.6, 7.0),
               ell('B', 26.4, 15.6, 3.8, 3.2),
               ell('L', 27.2, 16.7, 3.2, 2.3),
               rect('W', 28.0, 19.0, 0.95, 1.2),
               ell('P', 22.6, 16.4, 1.2, 0.85),
               rect('R', 19.5, 19.4, 5.8, 1.6, -12),
               rect('r', 20.0, 18.6, 4.6, 0.3, -12),
               poly('R', {{14.5, 19.6}, {8.0 + w0, 16.5 + w1}, {7.0 + w0, 18.8 + w1}, {13.8, 21.4}}),
               poly('Q', {{14.2, 20.6}, {8.6 - w0, 22.5 - w1}, {9.6 - w0, 24.2 - w1}, {14.8, 21.8}}),
               ell('Q', 14.6, 20.4, 1.5, 1.4),
               ell('B', 22.6, 23.0, 1.8, 3.2, 18, 0, 'D')};
    add(p, eye(23.2, 11.6, mood));
    p.push_back(ell('N', 29.9, 14.6, 1.3, 1.1));
    return p;
}

// carried by the flow, facing right: stretched out, paddling, bandana ends streaming back
Parts swim(Mood mood, int phase, int f) {
    const int k = phase ? 1 : -1;
    const auto [w0, w1] = wave(f);
    Parts p = {ell('T', 2.5, 18.5, 6.0, 2.4, -8 * k, 't'),
               ell('D', 9.5, 22.5 + 0.6 * k, 2.6, 1.3, -20),
               ell('B', 14, 17.5, 9.5, 5.6),
               ell('L', 15.5, 20.0, 6.0, 2.6),
               ell('B', 22.0, 21.5 - 1.2 * k, 1.6, 2.8, -50 + 25 * k, 0, 'D'),
               poly('R', {{19.0, 11.5}, {10.0 + w0, 8.5 + w1}, {9.5 + w0, 10.8 + w1}, {18.5, 13.5}}),
               poly('Q', {{18.8, 13.2}, {11.5 - w0, 13.6 - w1}, {12.0 - w0, 15.4 - w1}, {19.2, 14.6}}),
               ell('R', 21.0, 15.2, 1.9, 4.8, 10),
               ell('Q', 19.2, 12.6, 1.4, 1.3),
               ell('B', 22.0, 7.5, 2.5),
               ell('P', 22.0, 7.5, 1.2),
               ell('B', 26.5, 13.0, 7.2, 6.6),
               ell('L', 31.6, 15.4, 3.6, 2.8),
               ell('P', 26.0, 15.8, 1.2, 0.85)};
    add(p, eye(28.4, 11.4, mood));
    add(p, {ell('N', 34.8, 13.9, 1.2, 1.0), rect('W', 32.6, 18.0, 0.85, 1.0)});
    return p;
}

// peeking over the ruler: head and two paws
Parts perch(Mood mood, int f) {
    Parts p = {ell('B', 8.0, 6.0, 2.7), ell('P', 8.0, 6.0, 1.3), ell('B', 24.0, 6.0, 2.7), ell('P', 24.0, 6.0, 1.3),
               ell('B', 16, 13, 9.4, 8.5)};
    const Parts band = bandana(f, 21.0);
    p.push_back(band[0]);
    p.push_back(rect('r', 16, 20.3, 6.4, 0.3));
    p.insert(p.end(), band.begin() + 2, band.end());
    add(p, {ell('L', 16, 16.8, 4.6, 3.4), ell('P', 9.5, 15.8, 1.3, 0.9), ell('P', 22.5, 15.8, 1.3, 0.9),
            ell('B', 11.5, 23.6, 2.6, 1.7, 0, 0, 'D'), ell('B', 21.0, 23.6, 2.6, 1.7, 0, 0, 'D')});
    add(p, eye(12.4, 12.2, mood));
    add(p, eye(19.6, 12.2, mood));
    add(p, {ell('N', 16, 15.1, 1.7, 1.15), rect('W', 16, 19.1, 1.25, 1.25), rect('K', 16, 19.1, 0.18, 1.25)});
    return p;
}

Parts poseParts(Kind kind, const Pose &q) {
    switch (kind) {
    case Kind::Front: return front(q.mood, q.armUp, q.tap, q.f);
    case Kind::Side: return side(q.mood, q.f, q.step);
    case Kind::Swim: return swim(q.mood, q.phase, q.f);
    case Kind::Perch: return perch(q.mood, q.f);
    }
    return {};
}

}  // namespace

QRgb paletteColour(char key) {
    switch (key) {
    case 'K': return qRgb(52, 32, 20);       // outline
    case 'B': return qRgb(139, 90, 52);      // fur
    case 'D': return qRgb(106, 66, 38);      // fur shade
    case 'L': return qRgb(236, 205, 158);    // muzzle / belly
    case 'W': return qRgb(255, 255, 255);
    case 'E': return qRgb(30, 18, 10);       // eye
    case 'N': return qRgb(58, 34, 22);       // nose
    case 'P': return qRgb(222, 140, 118);    // cheeks / inner ear
    case 'T': return qRgb(92, 60, 36);       // tail
    case 't': return qRgb(70, 46, 28);       // tail hatch
    case 'R': return qRgb(198, 52, 38);      // bandana
    case 'r': return qRgb(232, 98, 70);      // bandana light
    case 'Q': return qRgb(142, 34, 26);      // bandana shade
    default: return qRgb(0, 0, 0);
    }
}

double feet(Kind kind) {
    switch (kind) {
    case Kind::Front: return 14.6;
    case Kind::Side: return 14.0;
    case Kind::Swim: return 7.0;
    case Kind::Perch: return 10.4;
    }
    return 14.0;
}

const char *kindName(Kind kind) {
    switch (kind) {
    case Kind::Front: return "front";
    case Kind::Side: return "side";
    case Kind::Swim: return "swim";
    case Kind::Perch: return "perch";
    }
    return "";
}

const char *moodName(Mood mood) {
    switch (mood) {
    case Mood::Open: return "open";
    case Mood::Closed: return "closed";
    case Mood::Happy: return "happy";
    case Mood::Worried: return "worried";
    case Mood::Dizzy: return "dizzy";
    }
    return "";
}

std::string rasterize(Kind kind, const Pose &pose, double rotDeg, double shrink, bool flip) {
    constexpr int N = CANVAS;
    const Parts parts = poseParts(kind, pose);
    const Pivot pv = pivotOf(kind);
    const double r = rotDeg * DEG;
    const double c = std::cos(r), s = std::sin(r);
    std::vector<double> xs(N * N), ys(N * N);
    for (int j = 0; j < N; ++j)
        for (int i = 0; i < N; ++i) {
            const double X = (double(i) + 0.5 - N / 2.0) / shrink;
            const double Y = (double(j) + 0.5 - N / 2.0) / shrink;
            const double cX = c * X, sY = s * Y, sX = s * X, cY = c * Y;
            double u = cX - sY;
            const double v = sX + cY;
            if (flip)
                u = -u;
            xs[j * N + i] = u + pv.x;
            ys[j * N + i] = v + pv.y;
        }
    std::string img(N * N, '.');
    std::vector<char> filled(N * N, 0), mask(N * N, 0);
    const auto pyMod = [](long a, long m) { return ((a % m) + m) % m; };
    for (const Part &part : parts) {
        bool any = false;
        for (int k = 0; k < N * N; ++k) {
            mask[k] = inside(part, xs[k], ys[k]);
            any = any || mask[k];
        }
        if (!any)
            continue;
        for (int k = 0; k < N * N; ++k)
            if (mask[k])
                img[k] = part.color;
        if (part.hatch) {
            for (int k = 0; k < N * N; ++k) {
                if (!mask[k])
                    continue;
                const long fu = long(std::floor(xs[k] + 50)), fv = long(std::floor(ys[k] * 0.9 + 50));
                if (pyMod(fu + fv, 3) == 0 || pyMod(fu - fv, 4) == 0)
                    img[k] = part.hatch;
            }
        }
        if (part.edge) {
            for (int j = 0; j < N; ++j)
                for (int i = 0; i < N; ++i) {
                    const int k = j * N + i;
                    if (!mask[k] || !filled[k])
                        continue;
                    // numpy.roll wraps round the canvas
                    const bool inner = mask[((j + N - 1) % N) * N + i] && mask[((j + 1) % N) * N + i] &&
                                       mask[j * N + (i + N - 1) % N] && mask[j * N + (i + 1) % N];
                    if (!inner)
                        img[k] = part.edge;
                }
        }
        for (int k = 0; k < N * N; ++k)
            filled[k] = filled[k] || mask[k];
    }
    // one dark outline round everything
    for (int j = 0; j < N; ++j)
        for (int i = 0; i < N; ++i) {
            const int k = j * N + i;
            if (filled[k])
                continue;
            const bool nb = (j > 0 && filled[k - N]) || (j < N - 1 && filled[k + N]) || (i > 0 && filled[k - 1]) ||
                            (i < N - 1 && filled[k + 1]);
            if (nb)
                img[k] = 'K';
        }
    return img;
}

int artScale(double dpr) { return std::max(2, int(std::floor(2.0 * dpr + 0.5))); }

double roundRotation(double rotDeg) {
    double r = std::nearbyint(rotDeg / 5.0) * 5.0;               // (Python's round: halves to even)
    r = std::fmod(r, 360.0);
    if (r < 0)
        r += 360.0;
    return r == 0.0 ? 0.0 : r;
}

double roundShrink(double shrink) { return std::max(0.05, std::nearbyint(shrink * 20.0) / 20.0); }

QImage frame(Kind kind, int scale, const Pose &pose, double rotDeg, double shrink, bool flip) {
    rotDeg = roundRotation(rotDeg);
    shrink = roundShrink(shrink);
    const QString key = QStringLiteral("%1|%2|%3|%4|%5|%6|%7|%8|%9|%10|%11|%12")
                            .arg(int(kind))
                            .arg(scale)
                            .arg(rotDeg)
                            .arg(shrink)
                            .arg(flip)
                            .arg(int(pose.mood))
                            .arg(pose.f)
                            .arg(pose.armUp)
                            .arg(pose.tap)
                            .arg(pose.step)
                            .arg(pose.phase)
                            .arg(0);
    static QMutex mutex;
    static QHash<QString, QImage> cache;
    {
        QMutexLocker lock(&mutex);
        const auto it = cache.constFind(key);
        if (it != cache.constEnd())
            return *it;
    }
    const std::string px = rasterize(kind, pose, rotDeg, shrink, flip);
    QImage img(CANVAS * scale, CANVAS * scale, QImage::Format_RGBA8888);
    img.fill(Qt::transparent);
    for (int j = 0; j < CANVAS; ++j) {
        for (int i = 0; i < CANVAS; ++i) {
            const char ch = px[size_t(j * CANVAS + i)];
            if (ch == '.')
                continue;
            const QRgb rgb = paletteColour(ch);
            for (int y = 0; y < scale; ++y) {
                auto *line = img.scanLine(j * scale + y);
                for (int x = 0; x < scale; ++x) {
                    uchar *o = line + 4 * (i * scale + x);
                    o[0] = uchar(qRed(rgb)), o[1] = uchar(qGreen(rgb)), o[2] = uchar(qBlue(rgb)), o[3] = 255;
                }
            }
        }
    }
    QMutexLocker lock(&mutex);
    if (cache.size() > 512)
        cache.clear();
    cache.insert(key, img);
    return img;
}

}  // namespace flowy::beaver
