// plot_export.cpp — PlotWidget's part of File → Export (V2-18; 1.x app/export/figure.py, animation.py): the figure's
// layers at any resolution and the animation's frames. export/figure.cpp puts them into PNG / SVG / PDF / GIF / MP4.
#include "plot/plot_widget.h"

#include "app/errors.h"
#include "plot/anim_gl.h"
#include "plot/pulse_lines.h"
#include "plot/stream_gl.h"
#include "theme/theme.h"

#include <QOpenGLContext>
#include <QOpenGLExtraFunctions>
#include <QPainter>

#include <algorithm>
#include <cmath>

namespace flowy::plot {

using physics::cplx;

namespace {
constexpr double LINE_PX = 1.7;                  // (plot_anim.cpp: a particle's trail line)
}

// ------------------------------------------------------------------------------------------------ the figure's frame
QSize PlotWidget::figureSize(bool mirror) const {
    if (!mirror)
        return size();
    // the right bar as wide as the left one, the top bar as tall as the bottom one
    const double right = data_.right() + data_.left();
    const double bottomBar = height() - data_.bottom();
    return QSize(int(std::lround(right)), int(std::lround(bottomBar + data_.height() + bottomBar)));
}

QPointF PlotWidget::figureOffset(bool mirror) const {
    if (!mirror)
        return {0, 0};
    return {0, (height() - data_.bottom()) - data_.top()};
}

// ------------------------------------------------------------------------------------------------ the per-pixel picture
bool PlotWidget::bandsPending() const { return bandsTimer_->isActive(); }

QImage PlotWidget::fieldPicture(double scale) {
    const int W = std::max(1, int(std::lround(data_.width() * scale)));
    const int H = std::max(1, int(std::lround(data_.height() * scale)));
    const FieldFrame f = prepareField(elements_, images_, view_, shownStreamSettings(), fieldLayers(), bands_);
    QImage img(W, H, QImage::Format_RGBA8888_Premultiplied);
    img.fill(Qt::transparent);
    img.setDevicePixelRatio(scale);
    if (!f.any())
        return img;
    bool done = false;
    if (exportOnCard_ && cardDraws() && context() && isValid()) {
        // the card, in the window's own context (as the screen): fast at 4× of a big window
        makeCurrent();
        QOpenGLExtraFunctions *gl = context()->extraFunctions();
        GLint maxSize = 0;
        gl->glGetIntegerv(GL_MAX_TEXTURE_SIZE, &maxSize);
        if (W <= maxSize && H <= maxSize) {
            if (!exportStreams_) {
                exportStreams_ = std::make_unique<StreamRenderer>();
                QString error;
                if (!exportStreams_->init(error)) {
                    errors::warning(QStringLiteral("export on the graphics card not possible: ") + error);
                    exportStreams_.reset();
                }
            }
            if (exportStreams_) {
                float px = 1, py = 1;
                exportStreams_->drawPicture(f, fieldStyle(), W, H, float(data_.width()), float(data_.height()),
                                            float(scale), 1.0f, px, py);
                std::vector<uchar> rgba(size_t(W) * size_t(H) * 4);
                gl->glPixelStorei(GL_PACK_ALIGNMENT, 1);
                gl->glReadPixels(0, 0, W, H, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
                for (int row = 0; row < H; ++row)
                    std::memcpy(img.scanLine(H - 1 - row), &rgba[size_t(row) * size_t(W) * 4], size_t(W) * 4);
                gl->glBindFramebuffer(GL_FRAMEBUFFER, defaultFramebufferObject());
                done = true;
            }
        }
        doneCurrent();
    }
    if (!done) {                                 // the processor: the shader's twin (the same picture)
        const std::vector<float> rgba = renderField(f, fieldStyle(), W, H, float(data_.width()),
                                                    float(data_.height()), float(scale));
        for (int row = 0; row < H; ++row) {
            uchar *line = img.scanLine(H - 1 - row);
            for (int x = 0; x < W * 4; ++x)
                line[x] = uchar(std::clamp(int(std::lround(rgba[size_t(row) * W * 4 + size_t(x)] * 255.0f)), 0, 255));
        }
    }
    return img;
}

void PlotWidget::paintFigureUnder(QPainter &p, double fieldScale) {
    if (!theme_)
        return;
    prepareFrame();
    if (showGrid_)
        drawGridOnCpu(p);
    p.drawImage(data_.topLeft(), fieldPicture(fieldScale));
}

void PlotWidget::paintFigureContent(QPainter &p) {
    paintPlotContent(p);
    drawLegend(p);
}

void PlotWidget::paintFigureAxes(QPainter &p, bool mirror, bool numbers) {
    drawAxes(p, axes_[0], axes_[1]);
    if (mirror)
        drawMirroredAxes(p, numbers);
}

void PlotWidget::paintFigureOver(QPainter &p, bool mirror, bool numbers, bool clipContent) {
    p.save();
    if (clipContent)                             // (the plot area clips what is on it, as 1.x's ViewBox)
        p.setClipRect(data_);
    paintFigureContent(p);
    p.restore();
    paintFigureAxes(p, mirror, numbers);
}

void PlotWidget::drawMirroredAxes(QPainter &p, bool numbers) {
    // the top and right axes: the bottom / left ones mirrored round the plot area (1.x mirrored_axes)
    const QColor ink = theme_->color("plot_axis");
    const double L = data_.left(), T = data_.top(), R = data_.right(), B = data_.bottom();
    p.save();
    p.setRenderHint(QPainter::Antialiasing, false);
    p.setRenderHint(QPainter::TextAntialiasing, true);
    auto px = [](double v) { return v + 0.5; };
    p.setPen(QPen(ink, 1));
    p.drawLine(QPointF(px(R + 1), px(T - 1)), QPointF(px(R + 1), px(B + 1)));   // right axis line
    p.drawLine(QPointF(px(L - 1), px(T - 1)), QPointF(px(R + 1), px(T - 1)));   // top axis line
    for (const AxisTick &t : axes_[0].ticks) {   // bottom → top: y' = T + (B − y)
        QColor c = ink;
        c.setAlpha(t.alpha);
        p.setPen(QPen(c, 1));
        p.drawLine(QPointF(px(std::floor(t.a.x())), px(std::floor(T + (B - t.a.y())))),
                   QPointF(px(std::floor(t.b.x())), px(std::floor(T + (B - t.b.y())))));
    }
    for (const AxisTick &t : axes_[1].ticks) {   // left → right: x' = R − (x − L)
        QColor c = ink;
        c.setAlpha(t.alpha);
        p.setPen(QPen(c, 1));
        p.drawLine(QPointF(px(std::floor(R - (t.a.x() - L))), px(std::floor(t.a.y()))),
                   QPointF(px(std::floor(R - (t.b.x() - L))), px(std::floor(t.b.y()))));
    }
    if (numbers) {
        p.setPen(ink);
        p.setFont(tickFont_);
        for (const AxisText &t : axes_[0].texts) {
            const QRectF r(t.rect.x(), T - (t.rect.bottom() - B), t.rect.width(), t.rect.height());
            int flags = t.flags;
            if (flags & Qt::AlignTop)
                flags = (flags & ~Qt::AlignTop) | Qt::AlignBottom;
            p.drawText(r, flags, t.text);
        }
        for (const AxisText &t : axes_[1].texts) {
            const QRectF r(R + (L - t.rect.right()), t.rect.y(), t.rect.width(), t.rect.height());
            int flags = t.flags;
            if (flags & Qt::AlignRight)
                flags = (flags & ~Qt::AlignRight) | Qt::AlignLeft;
            p.drawText(r, flags, t.text);
        }
        // the axis names: "x" over the top axis, "y" right of the right axis (turned as the left one)
        p.setFont(labelFont_);
        const QFontMetricsF lf(labelFont_);
        const double brH = std::ceil(lf.height()) + 8.0;
        const double bottomH = height() - 1.0 - B;
        const QString xs = QStringLiteral("x"), ys = QStringLiteral("y");
        const double brWx = lf.horizontalAdvance(xs) + 8.0, brWy = lf.horizontalAdvance(ys) + 8.0;
        const double lx = L + std::trunc(data_.width() / 2 - brWx / 2);
        const double ly = B + std::trunc(bottomH - brH + 5);
        const double ty = T - (ly + brH - B);
        p.drawText(QRectF(lx + 4, ty + 4, brWx - 8, brH - 8), Qt::AlignLeft | Qt::AlignTop | Qt::TextDontClip, xs);
        p.translate(R + (L - (1.0 - 5.0)) - brH, T + std::trunc(data_.height() / 2 + brWy / 2));
        p.rotate(-90);
        p.drawText(QRectF(4, 4, brWy - 8, brH - 8), Qt::AlignLeft | Qt::AlignTop | Qt::TextDontClip, ys);
    }
    p.restore();
}

// ------------------------------------------------------------------------------------------------ the animation
QImage PlotWidget::animImage(const AnimPicture &a, double dpr) {
    QImage img(std::max(1, a.w), std::max(1, a.h), QImage::Format_RGBA8888_Premultiplied);
    img.fill(Qt::transparent);
    if (a.valid())
        for (int row = 0; row < a.h; ++row) {
            uchar *line = img.scanLine(a.h - 1 - row);
            const float *src = &a.px[size_t(row) * size_t(a.w) * 4];
            for (int x = 0; x < a.w * 4; ++x)
                line[x] = uchar(std::clamp(int(std::lround(src[x] * 255.0f)), 0, 255));
        }
    img.setDevicePixelRatio(dpr);
    return img;
}

void PlotWidget::beginExportAnimation(int w, int h) {
    exporting_ = true;
    exportAnim_.resize(w, h);
    exportAnimFresh_ = true;
    if (animMode_ == AnimMode::Particles && paused_) {
        // paused: the screen's trails as they are (moving the particles would lose the paused moment; 1.x)
        AnimPicture screen;
        bool have = false;
        if (animGl_ && cardDraws() && context()) {
            makeCurrent();
            have = animGl_->read(AnimRenderer::Kind::Trails, screen);
            doneCurrent();
        } else if (cpuAnim_.valid()) {
            screen = cpuAnim_;
            have = true;
        }
        if (have && screen.valid())
            animCarry(exportAnim_, screen, float(screen.w) / float(w), float(screen.h) / float(h), 0.0f, 0.0f);
        exportAnimFresh_ = false;
    }
}

const AnimPicture &PlotWidget::exportAnimationFrame(double dt) {
    AnimPicture &pic = exportAnim_;
    if (!pic.valid() || !animated())
        return pic;
    const double scale = double(pic.w) / std::max(1.0, data_.width());
    if (paused_)
        dt = 0.0;
    if (animMode_ == AnimMode::Particles) {
        if (dt <= 0)
            return pic;
        particles_.step(dt, speedFactor(anim_.speed));
        const double tau = trailSeconds(anim_.trail);
        if (tau > 0 && !exportAnimFresh_)
            animFade(pic, trailKeep(dt, tau), trailEps(dt));
        else
            pic.clear();
        exportAnimFresh_ = false;
        std::vector<float> segs;
        particleSegments(segs, pic.w, pic.h, scale);
        animSegments(pic, segs, animPalette_, float(0.5 * LINE_PX * scale), PieceMap{}, false);
        return pic;
    }
    // Pulses: the time goes on, the pieces at the figure's resolution
    if (dt > 0 && pulsePeriod_ > 0) {
        const Rect v = view_.shown();
        const double ts = physics::timeScale({v.x0, v.x1, v.y0, v.y1}, pulseVTyp_, speedFactor(anim_.pulseSpeed));
        pulseClock_ = std::fmod(pulseClock_ + dt * ts / pulsePeriod_, 1e6);
    }
    preparePulses();
    pic.clear();
    const PulseLines *l = pulseLines_.get();
    if (!l || pulsePieces_.empty())
        return pic;
    const Rect v = view_.shown();
    PieceMap map;
    map.offX = float(v.x0 - l->ref.real());
    map.offY = float(v.y0 - l->ref.imag());
    map.scaleX = float(pic.w / v.width());
    map.scaleY = float(pic.h / v.height());
    animSegments(pic, pulsePieces_, animPalette_, float(0.5 * PULSE_PX * scale), map, true,
                 float(pulseClock_ - std::floor(pulseClock_)), float(pulseLength(anim_.pulseLength)), pulseRule());
    return pic;
}

void PlotWidget::endExportAnimation() {
    exporting_ = false;
    exportAnim_ = {};
    animLast_ = -1.0;                            // (the window's animation goes on from now, not from before)
    update();
}

}  // namespace flowy::plot
