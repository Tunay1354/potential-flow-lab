#include "export/figure.h"

#include "app_info.h"
#include "export/gif_writer.h"
#include "export/video_writer.h"
#include "plot/plot_widget.h"
#include "theme/theme.h"

#include <QApplication>
#include <QBuffer>
#include <QElapsedTimer>
#include <QFile>
#include <QImage>
#include <QPageSize>
#include <QPainter>
#include <QPdfWriter>
#include <QSvgGenerator>
#include <QThread>

#include <cmath>

namespace flowy::exporting {

namespace {

// the dark theme in the light one's colours while the figure is drawn (the screen's theme comes back)
class LightColours {
public:
    LightColours(plot::PlotWidget &plot, bool on) : plot_(plot), before_(plot.theme()) {
        if (on && before_ && before_->name() != QLatin1String("light"))
            plot_.applyTheme(Theme::light());
        else
            before_ = nullptr;
    }
    ~LightColours() {
        if (before_)
            plot_.applyTheme(*before_);
    }

private:
    plot::PlotWidget &plot_;
    const Theme *before_;
};

QColor backgroundColour(const plot::PlotWidget &plot, Background b) {
    if (b == Background::Transparent)
        return Qt::transparent;
    if (b == Background::White)
        return QColor(0xFF, 0xFF, 0xFF);
    return plot.theme() ? plot.theme()->color("plot_bg") : QColor(Qt::white);
}

void waitForPulses(plot::PlotWidget &plot) {
    // Pulses: their lines are worked out in the background — the figure waits for them (at most 30 s)
    QElapsedTimer t;
    t.start();
    while (plot.animMode() == plot::PlotWidget::AnimMode::Pulses && plot.pulsesPending() && t.elapsed() < 30000) {
        QApplication::processEvents(QEventLoop::AllEvents, 20);
        QThread::msleep(5);
    }
}

// the animation picture for a still figure (1.x _sharp_animation): run 1 s unseen (not when paused)
QImage animationForFigure(plot::PlotWidget &plot, double scale) {
    if (!plot.animated())
        return {};
    waitForPulses(plot);
    const QRectF d = plot.dataRect();
    plot.beginExportAnimation(std::max(1, int(std::lround(d.width() * scale))),
                              std::max(1, int(std::lround(d.height() * scale))));
    const plot::AnimPicture *pic = &plot.exportAnimationFrame(0.0);
    if (!plot.paused())
        for (int i = 0; i < FIGURE_WARMUP_FRAMES; ++i)
            pic = &plot.exportAnimationFrame(1.0 / 60.0);
    const QImage img = plot::PlotWidget::animImage(*pic, scale);
    plot.endExportAnimation();
    return img;
}

// the plot area's layers and the animation (widget coordinates, translated by the figure offset)
void paintUnder(QPainter &p, plot::PlotWidget &plot, const QSize &size, const QColor &bg, double fieldScale,
                bool mirror) {
    if (bg.alpha() > 0)
        p.fillRect(QRectF(0, 0, size.width(), size.height()), bg);
    p.save();
    p.translate(plot.figureOffset(mirror));
    plot.paintFigureUnder(p, fieldScale);
    p.restore();
}

QString svgBody(const std::function<void(QPainter &)> &paint, const QSize &size) {
    // SVG elements (no header) of what `paint` draws, by Qt's SVG generator
    QByteArray data;
    QBuffer buf(&data);
    buf.open(QIODevice::WriteOnly);
    QSvgGenerator gen;
    gen.setOutputDevice(&buf);
    gen.setSize(size);
    gen.setViewBox(QRect(QPoint(0, 0), size));
    gen.setResolution(96);
    {
        QPainter p(&gen);
        paint(p);
    }
    buf.close();
    QString text = QString::fromUtf8(data);
    int start = int(text.indexOf(QStringLiteral("</defs>")));
    if (start < 0)
        start = int(text.indexOf(QLatin1Char('>'), text.indexOf(QStringLiteral("</desc>")))) + 1;
    else
        start += 7;
    return text.mid(start, text.lastIndexOf(QStringLiteral("</svg>")) - start);
}

bool writeSvg(plot::PlotWidget &plot, const QString &path, const FigureOptions &o, const QImage &anim, QString *error) {
    // Qt's SVG generator cannot clip: the plot area and the axes are drawn apart and the plot area is clipped in the
    // file (1.x _write_svg)
    const QSize size = plot.figureSize(o.mirror);
    const QPointF off = plot.figureOffset(o.mirror);
    const QRectF d = plot.dataRect().translated(off);
    const QColor bg = backgroundColour(plot, o.background);
    const QString area = svgBody([&](QPainter &p) {
        paintUnder(p, plot, size, QColor(Qt::transparent), VECTOR_PICTURE_SCALE, o.mirror);
        p.translate(off);
        if (!anim.isNull())
            p.drawImage(plot.dataRect().topLeft(), anim);
        plot.paintFigureContent(p);
    }, size);
    const QString axes = svgBody([&](QPainter &p) {
        p.translate(off);
        plot.paintFigureAxes(p, o.mirror, o.mirrorNumbers);
    }, size);
    const double w = size.width(), h = size.height();
    const QString back = bg.alpha() == 0 ? QString()
        : QStringLiteral("<rect x=\"0\" y=\"0\" width=\"%1\" height=\"%2\" fill=\"%3\" stroke=\"none\"/>\n")
              .arg(w).arg(h).arg(bg.name());
    QString svg = QStringLiteral("<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"no\"?>\n"
                                 "<svg xmlns=\"http://www.w3.org/2000/svg\" xmlns:xlink=\"http://www.w3.org/1999/xlink\" "
                                 "version=\"1.2\" width=\"%1px\" height=\"%2px\" viewBox=\"0 0 %1 %2\">\n"
                                 "<title>%3 figure</title>\n"
                                 "<defs><clipPath id=\"plot-area\"><rect x=\"%4\" y=\"%5\" width=\"%6\" height=\"%7\"/>"
                                 "</clipPath></defs>\n")
                      .arg(w).arg(h).arg(QString::fromUtf8(app_info::APP_NAME))
                      .arg(d.x()).arg(d.y()).arg(d.width()).arg(d.height());
    svg += back + axes + QStringLiteral("\n<g clip-path=\"url(#plot-area)\">\n") + area + QStringLiteral("\n</g>\n</svg>\n");
    // the program's fonts are not on other computers: a common fallback for every one
    const std::pair<const char *, const char *> fallbacks[] = {
        {"IBM Plex Mono", "Consolas, 'Courier New', monospace"},
        {"Barlow Condensed", "'Arial Narrow', sans-serif"},
        {"Barlow", "'Segoe UI', Arial, sans-serif"}};
    for (const auto &[family, fallback] : fallbacks)
        svg.replace(QStringLiteral("font-family=\"%1\"").arg(QLatin1String(family)),
                    QStringLiteral("font-family=\"%1, %2\"").arg(QLatin1String(family), QLatin1String(fallback)));
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate) || f.write(svg.toUtf8()) < 0) {
        if (error)
            *error = QStringLiteral("Could not write %1: %2").arg(path, f.errorString());
        return false;
    }
    return true;
}

}  // namespace

int figurePixelsW(const plot::PlotWidget &plot, double scale, bool mirror) {
    return int(std::lround(plot.figureSize(mirror).width() * scale));
}

int figurePixelsH(const plot::PlotWidget &plot, double scale, bool mirror) {
    return int(std::lround(plot.figureSize(mirror).height() * scale));
}

int frameCount(int seconds, int fps) { return std::max(1, seconds * fps); }

bool renderFigure(plot::PlotWidget &plot, const QString &path, const FigureOptions &o, QString *error) {
    const QString fmt = o.format.toLower();
    if (fmt != QLatin1String("png") && fmt != QLatin1String("svg") && fmt != QLatin1String("pdf")) {
        if (error)
            *error = QStringLiteral("Unknown format: ") + o.format;
        return false;
    }
    LightColours light(plot, o.light);
    plot.prepareFrame();
    const QSize size = plot.figureSize(o.mirror);
    const QPointF off = plot.figureOffset(o.mirror);
    const QColor bg = backgroundColour(plot, o.background);
    const double k = fmt == QLatin1String("png") ? std::clamp(o.scale, 1.0, 4.0) : 1.0;
    const double pictureScale = fmt == QLatin1String("png") ? k : VECTOR_PICTURE_SCALE;
    const QImage anim = animationForFigure(plot, pictureScale);
    if (fmt == QLatin1String("png")) {
        QImage img(int(std::lround(size.width() * k)), int(std::lround(size.height() * k)), QImage::Format_ARGB32);
        img.setDevicePixelRatio(k);
        img.fill(Qt::transparent);
        {
            QPainter p(&img);
            p.setRenderHint(QPainter::Antialiasing, true);
            p.setRenderHint(QPainter::TextAntialiasing, true);
            paintUnder(p, plot, size, bg, pictureScale, o.mirror);
            p.translate(off);
            if (!anim.isNull())
                p.drawImage(plot.dataRect().topLeft(), anim);
            plot.paintFigureOver(p, o.mirror, o.mirrorNumbers);
        }
        img.setDevicePixelRatio(1.0);
        if (!img.save(path, "PNG")) {
            if (error)
                *error = QStringLiteral("Could not write ") + path;
            return false;
        }
        return true;
    }
    if (fmt == QLatin1String("svg"))
        return writeSvg(plot, path, o, anim, error);
    // PDF: 1 screen pixel = 1/96 inch, as the screen's lines
    QPdfWriter writer(path);
    writer.setResolution(96);
    writer.setPageSize(QPageSize(QSizeF(size.width() * 72.0 / 96.0, size.height() * 72.0 / 96.0), QPageSize::Point));
    writer.setPageMargins(QMarginsF(0, 0, 0, 0));
    writer.setTitle(QString::fromUtf8(app_info::APP_NAME) + QStringLiteral(" figure"));
    writer.setCreator(QString::fromUtf8(app_info::APP_NAME));
    {
        QPainter p(&writer);
        if (!p.isActive()) {
            if (error)
                *error = QStringLiteral("Could not write ") + path;
            return false;
        }
        paintUnder(p, plot, size, bg, pictureScale, o.mirror);
        p.translate(off);
        if (!anim.isNull())
            p.drawImage(plot.dataRect().topLeft(), anim);
        plot.paintFigureOver(p, o.mirror, o.mirrorNumbers);
    }
    if (!QFile::exists(path)) {
        if (error)
            *error = QStringLiteral("Could not write ") + path;
        return false;
    }
    return true;
}

bool renderAnimation(plot::PlotWidget &plot, const QString &path, const AnimationOptions &o,
                     const std::function<bool(int, int)> &progress, QString *error) {
    const QString fmt = o.format.toLower();
    auto fail = [&](const QString &why) {
        if (error)
            *error = why;
        QFile::remove(path);
        return false;
    };
    if (fmt != QLatin1String("gif") && fmt != QLatin1String("mp4"))
        return fail(QStringLiteral("Unknown format: ") + o.format);
    if (!plot.animated())
        return fail(QStringLiteral("Choose Particles or Pulses first (buttons above the plot)."));
    LightColours light(plot, o.light);
    plot.prepareFrame();
    waitForPulses(plot);
    const double k = std::clamp(o.scale, 1.0, 4.0);
    const QSize size = plot.figureSize(o.mirror);
    const QPointF off = plot.figureOffset(o.mirror);
    int W = int(std::lround(size.width() * k)), H = int(std::lround(size.height() * k));
    W -= W % 2;                                  // (H.264 needs even sizes)
    H -= H % 2;
    const QColor bg = backgroundColour(plot, o.background == Background::Transparent ? Background::Paper : o.background);
    // the still layers once: under (paper, grid, the per-pixel layers) and over (symbols, legends, axes)
    QImage under(W, H, QImage::Format_ARGB32_Premultiplied), over(W, H, QImage::Format_ARGB32_Premultiplied);
    under.setDevicePixelRatio(k);
    over.setDevicePixelRatio(k);
    under.fill(Qt::transparent);
    over.fill(Qt::transparent);
    {
        QPainter p(&under);
        p.setRenderHint(QPainter::Antialiasing, true);
        paintUnder(p, plot, QSize(int(W / k) + 1, int(H / k) + 1), bg, k, o.mirror);
    }
    {
        QPainter p(&over);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setRenderHint(QPainter::TextAntialiasing, true);
        p.translate(off);
        plot.paintFigureOver(p, o.mirror, o.mirrorNumbers);
    }
    const QRectF d = plot.dataRect();
    plot.beginExportAnimation(std::max(1, int(std::lround(d.width() * k))), std::max(1, int(std::lround(d.height() * k))));
    struct End {
        plot::PlotWidget &p;
        ~End() { p.endExportAnimation(); }
    } end{plot};
    const double dt = 1.0 / o.fps;
    for (int i = 0; i < int(ANIMATION_WARMUP_S * o.fps); ++i)
        plot.exportAnimationFrame(dt);
    GifWriter gif;
    VideoWriter video;
    const bool isGif = fmt == QLatin1String("gif");
    if (!(isGif ? gif.open(path, W, H, o.fps) : video.open(path, W, H, o.fps)))
        return fail(isGif ? gif.error() : video.error());
    const int n = frameCount(o.seconds, o.fps);
    for (int f = 0; f < n; ++f) {
        const QImage anim = plot::PlotWidget::animImage(plot.exportAnimationFrame(dt), k);
        QImage frame = under.copy();
        frame.setDevicePixelRatio(k);
        {
            QPainter p(&frame);
            p.translate(off);
            p.drawImage(d.topLeft(), anim);
            p.resetTransform();
            p.drawImage(QPointF(0, 0), over);
        }
        frame.setDevicePixelRatio(1.0);
        const QImage rgb = frame.convertToFormat(QImage::Format_RGB32);
        const bool ok = isGif ? gif.add(rgb) : video.add(rgb);
        if (!ok) {
            isGif ? gif.abort() : video.abort();
            return fail(QStringLiteral("Could not write %1: %2").arg(path, isGif ? gif.error() : video.error()));
        }
        if (progress && !progress(f + 1, n)) {
            isGif ? gif.abort() : video.abort();
            return fail(QStringLiteral("cancelled"));
        }
    }
    const bool ok = isGif ? gif.close() : video.close();
    if (!ok)
        return fail(QStringLiteral("Could not write %1: %2").arg(path, isGif ? gif.error() : video.error()));
    return true;
}

}  // namespace flowy::exporting
