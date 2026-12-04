// gpu_report.cpp — Help → Save a GPU report (V2-06e).
//
// Seams at the tiles showed on his NVIDIA card only: the tests (llvmpipe), the twin and the server's window are right.
// The report measures what the card itself does, in the window's own OpenGL context and state, and compares it with the
// shader's C++ twin pixel by pixel and tile by tile, so the cause can be told apart:
//   the pixel's tile / level / table value / tile info differ → the data the card reads (an upload, a texture fetch);
//   ψ or w differ → the card's arithmetic (the formulas themselves);
//   only the multisampled copy or the window differ → the way the window draws (its samples, origin, state).
// frame.json holds the whole frame (records, tiles, tables), so the server can rebuild exactly the same picture.
#include "plot/plot_widget.h"

#include "app_info.h"
#include "plot/stream_gl.h"

#include <QColor>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QOpenGLContext>
#include <QOpenGLFramebufferObject>
#include <QPainter>
#include <QScreen>
#include <QTextStream>

#include <algorithm>
#include <cmath>

namespace flowy::plot {

namespace {

QString glString(QOpenGLExtraFunctions *gl, GLenum name) {
    const GLubyte *s = gl->glGetString(name);
    return s ? QString::fromLatin1(reinterpret_cast<const char *>(s)) : QStringLiteral("?");
}

QString glErrors(QOpenGLExtraFunctions *gl) {
    QStringList e;
    for (int i = 0; i < 8; ++i) {
        const GLenum err = gl->glGetError();
        if (err == GL_NO_ERROR)
            break;
        e << QStringLiteral("0x%1").arg(err, 4, 16, QLatin1Char('0'));
    }
    return e.isEmpty() ? QStringLiteral("none") : e.join(QLatin1Char(' '));
}

QJsonArray floats(const std::vector<float> &v) {
    QJsonArray a;
    for (float x : v)
        a.append(double(x));
    return a;
}

QJsonArray doubles(const std::vector<double> &v) {
    QJsonArray a;
    for (double x : v)
        a.append(x);
    return a;
}

// one tile's counts (the twin's tile of each pixel)
struct TileStats {
    long pixels = 0, fluid = 0;
    long fluidDiffer = 0, tileDiffer = 0, levelDiffer = 0, tableWrong = 0, infoWrong = 0, jumpsDiffer = 0;
    long psiFar = 0;             // ψ differs by more than PSI_PX device px of line shift
    double psiMaxPx = 0.0, wMaxRel = 0.0;
    long coverDiffer = 0, msaaDiffer = 0, nan = 0;
    double coverSum = 0.0;
};

constexpr double PSI_PX = 0.25;      // a ψ difference that moves a line by more than this (device px) counts
constexpr float COVER_TOL = 0.25f;   // coverage (0 … 1)
constexpr float MSAA_TOL = 0.3f;     // the multisampled copy (8 bits, samples averaged)

}  // namespace

void PlotWidget::captureState() {
    GpuCapture &c = *capture_;
    QOpenGLExtraFunctions *gl = QOpenGLContext::currentContext()->extraFunctions();
    glErrors(gl);                                                  // (errors from before: not ours)
    auto on = [&](GLenum cap, const char *name) {
        const bool e = gl->glIsEnabled(cap);
        const bool bad = gl->glGetError() != GL_NO_ERROR;          // (a capability this version does not know)
        c.state << QStringLiteral("%1: %2").arg(QLatin1String(name), bad ? QStringLiteral("n/a")
                                                                         : e ? QStringLiteral("ON")
                                                                             : QStringLiteral("off"));
    };
    auto ints = [&](GLenum what, int n, const char *name) {
        GLint v[4] = {0, 0, 0, 0};
        gl->glGetIntegerv(what, v);
        const bool bad = gl->glGetError() != GL_NO_ERROR;
        QStringList t;
        for (int i = 0; i < n; ++i)
            t << QString::number(v[i]);
        const QString text = bad ? QStringLiteral("n/a") : t.join(QLatin1Char(' '));
        c.state << QStringLiteral("%1: %2").arg(QLatin1String(name), text);
        return v[0];
    };
    on(GL_SCISSOR_TEST, "GL_SCISSOR_TEST");
    ints(GL_SCISSOR_BOX, 4, "GL_SCISSOR_BOX");
    ints(GL_VIEWPORT, 4, "GL_VIEWPORT (before the lines)");
    on(GL_STENCIL_TEST, "GL_STENCIL_TEST");
    on(GL_DEPTH_TEST, "GL_DEPTH_TEST");
    on(GL_BLEND, "GL_BLEND (after the grid)");
    on(GL_CULL_FACE, "GL_CULL_FACE");
    on(GL_DITHER, "GL_DITHER");
    on(GL_POLYGON_OFFSET_FILL, "GL_POLYGON_OFFSET_FILL");
    on(0x809D, "GL_MULTISAMPLE");
    on(GL_SAMPLE_ALPHA_TO_COVERAGE, "GL_SAMPLE_ALPHA_TO_COVERAGE");
    on(GL_SAMPLE_COVERAGE, "GL_SAMPLE_COVERAGE");
    on(0x8C36, "GL_SAMPLE_SHADING");
    on(0x8DB9, "GL_FRAMEBUFFER_SRGB");
    on(GL_RASTERIZER_DISCARD, "GL_RASTERIZER_DISCARD");
    GLboolean mask[4] = {0, 0, 0, 0};
    gl->glGetBooleanv(GL_COLOR_WRITEMASK, mask);
    c.state << QStringLiteral("GL_COLOR_WRITEMASK: %1 %2 %3 %4").arg(mask[0]).arg(mask[1]).arg(mask[2]).arg(mask[3]);
    c.samples = ints(GL_SAMPLES, 1, "GL_SAMPLES (the window's picture)");
    ints(GL_SAMPLE_BUFFERS, 1, "GL_SAMPLE_BUFFERS");
    ints(GL_DRAW_FRAMEBUFFER_BINDING, 1, "GL_DRAW_FRAMEBUFFER_BINDING");
    c.state << QStringLiteral("defaultFramebufferObject: %1").arg(defaultFramebufferObject());
    ints(GL_CURRENT_PROGRAM, 1, "GL_CURRENT_PROGRAM");
    ints(GL_ACTIVE_TEXTURE, 1, "GL_ACTIVE_TEXTURE");
    ints(GL_UNPACK_ROW_LENGTH, 1, "GL_UNPACK_ROW_LENGTH");
    ints(GL_UNPACK_SKIP_ROWS, 1, "GL_UNPACK_SKIP_ROWS");
    ints(GL_UNPACK_SKIP_PIXELS, 1, "GL_UNPACK_SKIP_PIXELS");
    ints(GL_UNPACK_ALIGNMENT, 1, "GL_UNPACK_ALIGNMENT");
    ints(GL_PIXEL_UNPACK_BUFFER_BINDING, 1, "GL_PIXEL_UNPACK_BUFFER_BINDING");
    ints(GL_MAX_TEXTURE_SIZE, 1, "GL_MAX_TEXTURE_SIZE");
    ints(GL_MAX_SAMPLES, 1, "GL_MAX_SAMPLES");
    c.state << QStringLiteral("GL_SHADING_LANGUAGE_VERSION: %1").arg(glString(gl, GL_SHADING_LANGUAGE_VERSION));
    glErrors(gl);
}

void PlotWidget::captureStreams() {
    GpuCapture &c = *capture_;
    c.done = true;
    QOpenGLExtraFunctions *gl = QOpenGLContext::currentContext()->extraFunctions();
    if (!gpu_.ok || !streams_ || !showStreamlines_) {
        c.note = QStringLiteral("the streamlines are not drawn on the GPU here");
        return;
    }
    c.f = prepareStream(elements_, images_, view_, streamSettings_);
    if (!c.f.draw || !dataViewport(c.vx, c.vy, c.vw, c.vh)) {
        c.note = QStringLiteral("no streamlines in this view");
        return;
    }
    const qreal dpr = devicePixelRatioF();
    c.dpr = float(dpr);
    c.areaW = float(data_.width());
    c.areaH = float(data_.height());
    c.fullW = int(std::lround(width() * dpr));
    c.fullH = int(std::lround(height() * dpr));
    c.scale = lastScale_;
    const GLuint target = defaultFramebufferObject();
    const int n = c.vw * c.vh;
    glErrors(gl);

    // 1) the window's own picture of this frame (grid + lines), resolved out of its multisampled buffer
    {
        QOpenGLFramebufferObject resolve(c.fullW, c.fullH);
        gl->glBindFramebuffer(GL_READ_FRAMEBUFFER, target);
        gl->glBindFramebuffer(GL_DRAW_FRAMEBUFFER, resolve.handle());
        gl->glBlitFramebuffer(0, 0, c.fullW, c.fullH, 0, 0, c.fullW, c.fullH, GL_COLOR_BUFFER_BIT, GL_NEAREST);
        gl->glBindFramebuffer(GL_FRAMEBUFFER, resolve.handle());
        c.window.assign(size_t(n) * 4, 0);
        gl->glPixelStorei(GL_PACK_ALIGNMENT, 1);
        gl->glReadPixels(c.vx, c.vy, c.vw, c.vh, GL_RGBA, GL_UNSIGNED_BYTE, c.window.data());
        c.errors << QStringLiteral("window picture: %1").arg(glErrors(gl));
    }
    const QColor white(255, 255, 255);
    // 2) the shader's values: four passes into a float picture of the data area (origin 0, the window's dpr)
    {
        QOpenGLFramebufferObjectFormat ff;
        ff.setInternalTextureFormat(GL_RGBA32F);
        QOpenGLFramebufferObject fbo(c.vw, c.vh, ff);
        for (int mode = 0; mode < 4; ++mode) {
            fbo.bind();
            gl->glViewport(0, 0, c.vw, c.vh);
            gl->glClearColor(0, 0, 0, 0);
            gl->glClear(GL_COLOR_BUFFER_BIT);
            streams_->draw(c.f, 0, 0, c.areaW, c.areaH, c.dpr, white, 0.0f, mode);
            c.pass[mode].assign(size_t(n) * 4, 0.0f);
            gl->glReadPixels(0, 0, c.vw, c.vh, GL_RGBA, GL_FLOAT, c.pass[mode].data());
            c.errors << QStringLiteral("pass %1: %2").arg(mode).arg(glErrors(gl));
        }
    }
    // 3) a copy drawn exactly like the window's lines: a picture of the whole widget with the window's samples, the
    //    lines at the data area's origin
    {
        QOpenGLFramebufferObjectFormat ff;
        ff.setSamples(c.samples);
        QOpenGLFramebufferObject ms(c.fullW, c.fullH, ff);
        QOpenGLFramebufferObject resolve(c.fullW, c.fullH);
        ms.bind();
        gl->glViewport(0, 0, c.fullW, c.fullH);
        gl->glClearColor(0, 0, 0, 0);
        gl->glClear(GL_COLOR_BUFFER_BIT);
        FieldFrame lines;
        lines.psi = c.f;
        FieldStyle style;
        style.streamline = {1.0f, 1.0f, 1.0f};
        streams_->drawScaled(lines, style, c.vx, c.vy, c.vw, c.vh, c.areaW, c.areaH, c.dpr, 1.0f, ms.handle());
        gl->glBindFramebuffer(GL_READ_FRAMEBUFFER, ms.handle());
        gl->glBindFramebuffer(GL_DRAW_FRAMEBUFFER, resolve.handle());
        gl->glBlitFramebuffer(0, 0, c.fullW, c.fullH, 0, 0, c.fullW, c.fullH, GL_COLOR_BUFFER_BIT, GL_NEAREST);
        gl->glBindFramebuffer(GL_FRAMEBUFFER, resolve.handle());
        c.msaa.assign(size_t(n) * 4, 0);
        gl->glPixelStorei(GL_PACK_ALIGNMENT, 1);
        gl->glReadPixels(c.vx, c.vy, c.vw, c.vh, GL_RGBA, GL_UNSIGNED_BYTE, c.msaa.data());
        c.errors << QStringLiteral("multisampled copy: %1").arg(glErrors(gl));
    }
    gl->glPixelStorei(GL_PACK_ALIGNMENT, 4);
    gl->glBindFramebuffer(GL_FRAMEBUFFER, target);                  // (back to the window, as the painter left it)
    gl->glViewport(0, 0, c.fullW, c.fullH);
}

PlotWidget::GpuReport PlotWidget::saveGpuReport(const QString &dirPath) {
    GpuReport rep;
    if (!gpu_.ok || !streams_) {
        rep.note = QStringLiteral("no OpenGL 3.3 streamline renderer here");
        return rep;
    }
    QDir dir(dirPath);
    if (!dir.mkpath(QStringLiteral("."))) {
        rep.note = QStringLiteral("cannot make the folder %1").arg(dirPath);
        return rep;
    }
    // the pictures: taken inside the next frame (a sharp one), in the state the window draws in
    capture_ = std::make_unique<GpuCapture>();
    sharpFrame_ = true;
    repaint();
    std::unique_ptr<GpuCapture> cap = std::move(capture_);
    if (!cap->done) {
        rep.note = QStringLiteral("the plot did not draw a frame (is the window visible?)");
        return rep;
    }
    const QImage shown = grabFramebuffer();                       // what the window shows (axes and symbols too)
    shown.save(dir.filePath(QStringLiteral("window.png")));
    if (!cap->note.isEmpty()) {
        rep.note = cap->note;
        return rep;
    }
    const GpuCapture &c = *cap;
    const StreamFrame &f = c.f;
    const int W = c.vw, H = c.vh;
    constexpr int NT = STREAM_TILES * STREAM_TILES;
    std::vector<TileStats> tiles(NT);
    QImage gpuImg(W, H, QImage::Format_RGB32), cpuImg(W, H, QImage::Format_RGB32), msImg(W, H, QImage::Format_RGB32),
        winImg(W, H, QImage::Format_RGB32), diffImg(W, H, QImage::Format_RGB32);
    auto ink = [](float cov) {
        const int g = std::clamp(int(std::lround(255.0 * (1.0 - double(cov)))), 0, 255);
        return qRgb(g, g, g);
    };
    QFile csvFile(dir.filePath(QStringLiteral("mismatches.csv")));
    if (!csvFile.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
        rep.note = QStringLiteral("cannot write into %1").arg(dirPath);
        return rep;
    }
    QTextStream csv(&csvFile);
    csv << "col,row_from_bottom,tile_cpu,tile_gpu,level_cpu,level_gpu,table_cpu,table_gpu,psi_cpu,psi_gpu,shift_px,"
           "wx_cpu,wx_gpu,wy_cpu,wy_gpu,jumps_cpu,jumps_gpu,cover_cpu,cover_gpu,cover_msaa\n";
    std::vector<int> rowsPerTile(NT, 0);
    long rows = 0;
    for (int row = 0; row < H; ++row) {
        const int y = H - 1 - row;                                 // (images: top row first)
        for (int col = 0; col < W; ++col) {
            const size_t k = (size_t(row) * W + col) * 4;
            // the pixel's position exactly as the shader works it out (gl_FragCoord − origin, here origin 0)
            const float devX = float(col) + 0.5f, devY = float(row) + 0.5f;
            const float px = (devX / c.dpr - 0.5f * c.areaW) * f.upp, py = (devY / c.dpr - 0.5f * c.areaH) * f.upp;
            const StreamProbe pr = streamProbe(f, px, py, c.dpr);
            const StreamPixel &s = pr.pixel;
            TileStats &t = tiles[size_t(s.tile)];
            ++t.pixels;
            const float *p0 = &c.pass[0][k], *p1 = &c.pass[1][k], *p2 = &c.pass[2][k], *p3 = &c.pass[3][k];
            const bool gpuFluid = p2[0] > 0.5f;
            const bool cpuFluid = s.fluid;
            const float covG = p0[3], covC = pr.coverage, covM = c.msaa[k + 3] / 255.0f;
            bool bad = false, psiBad = false;
            if (!std::isfinite(p0[3]) || !std::isfinite(p1[0]) || !std::isfinite(p1[1]))
                ++t.nan;
            if (gpuFluid != cpuFluid) {
                ++t.fluidDiffer;
                bad = true;
            }
            int tileG = -1, levelG = -1;
            double shift = 0.0;
            if (gpuFluid && cpuFluid) {
                ++t.fluid;
                tileG = int(std::lround(p2[0])) - 1;
                levelG = int(std::lround(p2[1]));
                if (tileG != s.tile) {
                    ++t.tileDiffer;
                    bad = true;
                }
                if (levelG != pr.m1)
                    ++t.levelDiffer;                               // (a level step on a hair of speed: not a fault)
                // what the card read must be exactly what was uploaded for the tile / level it used
                if (tileG >= 0 && tileG < NT && levelG >= 0 && levelG < STREAM_LEVELS) {
                    if (p2[2] != f.tables[size_t(tileG) * STREAM_LEVELS + size_t(levelG)]) {
                        ++t.tableWrong;
                        bad = true;
                    }
                    const float *info = &f.tiles[size_t(tileG) * 8];
                    if (p2[3] != info[0] || p3[0] != info[1] || p3[1] != info[2] || p3[2] != info[4]
                        || p3[3] != info[5]) {
                        ++t.infoWrong;
                        bad = true;
                    }
                } else {
                    ++t.tableWrong;
                    bad = true;
                }
                const double speed = std::hypot(double(s.wx), double(s.wy));
                const double toPx = double(c.dpr) / (std::max(speed, 1e-30) * f.upp);
                shift = std::abs(double(p1[0]) - double(s.psi)) * toPx;
                if (std::isfinite(shift)) {
                    t.psiMaxPx = std::max(t.psiMaxPx, shift);
                    if (shift > PSI_PX && pr.coverage + covG > 0.0f) {   // (where a line is drawn or should be)
                        ++t.psiFar;
                        psiBad = true;
                    }
                }
                const double dw = std::hypot(double(p1[1]) - s.wx, double(p1[2]) - s.wy);
                if (speed > 0 && std::isfinite(dw))
                    t.wMaxRel = std::max(t.wMaxRel, dw / speed);
                if (p1[3] != s.jumps) {
                    ++t.jumpsDiffer;
                    bad = true;
                }
            }
            const bool coverBad = std::abs(covG - covC) > COVER_TOL;
            const bool msaaBad = std::abs(covM - covC) > MSAA_TOL;
            t.coverSum += std::abs(double(covG) - covC);
            t.coverDiffer += coverBad ? 1 : 0;
            t.msaaDiffer += msaaBad ? 1 : 0;
            gpuImg.setPixel(col, y, ink(covG));
            cpuImg.setPixel(col, y, ink(covC));
            msImg.setPixel(col, y, ink(covM));
            winImg.setPixel(col, y, qRgb(c.window[k], c.window[k + 1], c.window[k + 2]));
            QRgb d = ink(0.25f * covC);
            if (bad || coverBad)
                d = qRgb(220, 30, 30);                             // the card's lines differ (or what it read)
            else if (msaaBad)
                d = qRgb(240, 150, 0);                             // only the copy drawn like the window
            else if (psiBad)
                d = qRgb(40, 90, 230);                             // ψ off, the lines not (yet) visibly
            diffImg.setPixel(col, y, d);
            if ((bad || coverBad || msaaBad || psiBad) && rowsPerTile[size_t(s.tile)] < 25 && rows < 400) {
                ++rowsPerTile[size_t(s.tile)];
                ++rows;
                csv << col << ',' << row << ',' << s.tile << ',' << tileG << ',' << pr.m1 << ',' << levelG << ','
                    << QString::number(pr.table, 'g', 9) << ',' << QString::number(p2[2], 'g', 9) << ','
                    << QString::number(s.psi, 'g', 9) << ',' << QString::number(p1[0], 'g', 9) << ','
                    << QString::number(shift, 'g', 4) << ',' << QString::number(s.wx, 'g', 9) << ','
                    << QString::number(p1[1], 'g', 9) << ',' << QString::number(s.wy, 'g', 9) << ','
                    << QString::number(p1[2], 'g', 9) << ',' << s.jumps << ',' << p1[3] << ','
                    << QString::number(covC, 'g', 4) << ',' << QString::number(covG, 'g', 4) << ','
                    << QString::number(covM, 'g', 4) << '\n';
            }
        }
    }
    csvFile.close();
    // the tiles' borders on the difference picture
    {
        QPainter p(&diffImg);
        p.setPen(QPen(QColor(0, 160, 80), 1, Qt::DashLine));
        for (int i = 1; i < STREAM_TILES; ++i) {
            const double bx = (double(i) * f.tileW - f.halfW) / f.upp * c.dpr + 0.5 * W;
            const double by = (double(i) * f.tileH - f.halfH) / f.upp * c.dpr + 0.5 * H;
            p.drawLine(QPointF(bx, 0), QPointF(bx, H));
            p.drawLine(QPointF(0, H - by), QPointF(W, H - by));
        }
    }
    gpuImg.save(dir.filePath(QStringLiteral("gpu.png")));
    cpuImg.save(dir.filePath(QStringLiteral("cpu.png")));
    msImg.save(dir.filePath(QStringLiteral("gpu_like_window.png")));
    winImg.save(dir.filePath(QStringLiteral("window_lines.png")));
    diffImg.save(dir.filePath(QStringLiteral("diff.png")));

    // frame.json: everything the shader was given
    {
        QJsonObject o;
        o[QStringLiteral("view")] = QJsonArray{view_.shown().x0, view_.shown().x1, view_.shown().y0, view_.shown().y1};
        o[QStringLiteral("viewport")] = QJsonArray{c.vx, c.vy, c.vw, c.vh};
        o[QStringLiteral("full")] = QJsonArray{c.fullW, c.fullH};
        o[QStringLiteral("area")] = QJsonArray{double(c.areaW), double(c.areaH)};
        o[QStringLiteral("dpr")] = double(c.dpr);
        o[QStringLiteral("samples")] = c.samples;
        o[QStringLiteral("density")] = streamSettings_.density;
        o[QStringLiteral("lineWidth")] = streamSettings_.lineWidth;
        o[QStringLiteral("count")] = f.count;
        o[QStringLiteral("records")] = f.records;
        o[QStringLiteral("elements")] = floats(f.elements);
        o[QStringLiteral("tiles")] = floats(f.tiles);
        o[QStringLiteral("tables")] = floats(f.tables);
        o[QStringLiteral("refHi")] = doubles(f.refHi);
        o[QStringLiteral("refLo")] = doubles(f.refLo);
        o[QStringLiteral("scalars")] = QJsonObject{
            {QStringLiteral("halfW"), double(f.halfW)}, {QStringLiteral("halfH"), double(f.halfH)},
            {QStringLiteral("tileW"), double(f.tileW)}, {QStringLiteral("tileH"), double(f.tileH)},
            {QStringLiteral("q"), double(f.q)}, {QStringLiteral("base"), double(f.base)},
            {QStringLiteral("upp"), double(f.upp)}, {QStringLiteral("sminPx"), double(f.sminPx)},
            {QStringLiteral("slowFloor"), double(f.slowFloor)}, {QStringLiteral("lineWidthPx"), double(f.lineWidthPx)},
            {QStringLiteral("masked"), f.masked}, {QStringLiteral("kN"), f.kN},
            {QStringLiteral("jumpUnit"), f.jumpUnit}, {QStringLiteral("jumpsWhole"), f.jumpsWhole},
            {QStringLiteral("norm"), f.norm}, {QStringLiteral("quantum"), f.quantum},
            {QStringLiteral("cx"), f.cx}, {QStringLiteral("cy"), f.cy}};
        QFile jf(dir.filePath(QStringLiteral("frame.json")));
        if (jf.open(QIODevice::WriteOnly | QIODevice::Truncate))
            jf.write(QJsonDocument(o).toJson(QJsonDocument::Compact));
    }

    // report.txt
    TileStats all;
    QStringList badTiles;
    for (int i = 0; i < NT; ++i) {
        const TileStats &t = tiles[size_t(i)];
        all.pixels += t.pixels;
        all.fluid += t.fluid;
        all.fluidDiffer += t.fluidDiffer;
        all.tileDiffer += t.tileDiffer;
        all.levelDiffer += t.levelDiffer;
        all.tableWrong += t.tableWrong;
        all.infoWrong += t.infoWrong;
        all.jumpsDiffer += t.jumpsDiffer;
        all.psiFar += t.psiFar;
        all.psiMaxPx = std::max(all.psiMaxPx, t.psiMaxPx);
        all.wMaxRel = std::max(all.wMaxRel, t.wMaxRel);
        all.coverDiffer += t.coverDiffer;
        all.msaaDiffer += t.msaaDiffer;
        all.nan += t.nan;
        all.coverSum += t.coverSum;
        const long limit = std::max(2L, t.pixels / 2000);
        if (t.coverDiffer > limit || t.msaaDiffer > limit || t.tableWrong + t.infoWrong + t.tileDiffer > 0
            || t.psiFar > limit)
            badTiles << QString::number(i);
    }
    const long limit = std::max(2L, all.pixels / 2000);
    const bool dataOk = all.tableWrong == 0 && all.infoWrong == 0 && all.tileDiffer == 0;
    const bool mathOk = all.psiFar <= limit && all.jumpsDiffer <= limit && all.fluidDiffer <= limit;
    const bool coverOk = all.coverDiffer <= limit;
    const bool windowOk = all.msaaDiffer <= limit;
    rep.same = dataOk && mathOk && coverOk && windowOk;

    QStringList verdict;
    if (rep.same)
        verdict << QStringLiteral("The card computes and draws this view as the CPU does (every tile).");
    if (!dataOk)
        verdict << QStringLiteral("The card read different data: tile index / table / tile info (an upload or a "
                                  "texture read).");
    if (dataOk && !mathOk)
        verdict << QStringLiteral("The card's ψ / w differ from the CPU's (its arithmetic), in tiles %1.")
                       .arg(badTiles.join(QStringLiteral(", ")));
    if (dataOk && mathOk && !coverOk)
        verdict << QStringLiteral("The card's coverage differs although ψ and w match.");
    if (!windowOk && coverOk)
        verdict << QStringLiteral("Only the copy drawn like the window differs (multisampling / origin / state).");
    if (!rep.same && !badTiles.isEmpty())
        verdict << QStringLiteral("Tiles with differences: %1 (diff.png: red / orange / blue).")
                       .arg(badTiles.join(QStringLiteral(", ")));

    QFile rf(dir.filePath(QStringLiteral("report.txt")));
    if (rf.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
        QTextStream r(&rf);
        r << app_info::APP_NAME << ' ' << app_info::APP_VERSION << " (" << app_info::STAGE << ") - GPU report, build "
          << __DATE__ << ' ' << __TIME__ << '\n';
        r << "made: " << QDateTime::currentDateTime().toString(Qt::ISODate) << "\n\n";
        r << "== verdict ==\n" << verdict.join(QLatin1Char('\n')) << "\n\n";
        r << "== graphics card ==\n";
        r << "vendor: " << gpu_.vendor << "\nrenderer: " << gpu_.renderer << "\nversion: " << gpu_.version << '\n';
        const QScreen *scr = screen();
        r << "screen: " << (scr ? scr->name() : QStringLiteral("?")) << ", " << (scr ? scr->refreshRate() : 0.0)
          << " Hz, device pixel ratio " << c.dpr << '\n';
        r << "widget: " << width() << " x " << height() << " logical, " << c.fullW << " x " << c.fullH << " device\n";
        r << "data area: " << c.areaW << " x " << c.areaH << " logical; viewport " << c.vx << ' ' << c.vy << ' '
          << c.vw << ' ' << c.vh << " device\n";
        r << "resolution scale of the last frame: " << c.scale << ", streamline pass " << lastPassMs_ << " ms\n\n";
        r << "== OpenGL state when the window draws its lines ==\n" << c.state.join(QLatin1Char('\n')) << '\n';
        r << "errors: " << c.errors.join(QStringLiteral("; ")) << "\n\n";
        r << "== the frame ==\n";
        const Rect v = view_.shown();
        r << "view: x " << QString::number(v.x0, 'g', 17) << " .. " << QString::number(v.x1, 'g', 17) << ", y "
          << QString::number(v.y0, 'g', 17) << " .. " << QString::number(v.y1, 'g', 17) << '\n';
        r << "density " << streamSettings_.density << ", line width " << streamSettings_.lineWidth << '\n';
        r << "records " << f.records << " (loop " << f.count << "), kN " << f.kN << ", base " << f.base << ", q "
          << f.q << ", jumpsWhole " << f.jumpsWhole << ", slow floor " << f.slowFloor << ", upp " << f.upp
          << ", masked " << f.masked << '\n';
        r << "tiles " << STREAM_TILES << " x " << STREAM_TILES << ", tile " << f.tileW << " x " << f.tileH
          << " data units\n\n";
        r << "== every tile (row by row from the bottom left; the CPU's tile of each pixel) ==\n";
        r << "tile pixels fluid | fluid tile table info jumps | levelDiff | psi>" << PSI_PX
          << "px psiMax(px) wMax(rel) "
             "| cover>" << COVER_TOL << " msaa>" << MSAA_TOL << " meanCover NaN | series(head,J)\n";
        for (int i = 0; i < NT; ++i) {
            const TileStats &t = tiles[size_t(i)];
            r << QString::asprintf("%4d %6ld %6ld | %5ld %4ld %5ld %4ld %5ld | %9ld | %6ld %10.3g %9.2g | %6ld %6ld "
                                   "%9.2g %3ld | %g,%g\n",
                                   i, t.pixels, t.fluid, t.fluidDiffer, t.tileDiffer, t.tableWrong, t.infoWrong,
                                   t.jumpsDiffer, t.levelDiffer, t.psiFar, t.psiMaxPx, t.wMaxRel, t.coverDiffer,
                                   t.msaaDiffer, t.pixels ? t.coverSum / t.pixels : 0.0, t.nan,
                                   double(f.tiles[size_t(i) * 8]), double(f.tiles[size_t(i) * 8 + 1]));
        }
        r << QString::asprintf(" all %6ld %6ld | %5ld %4ld %5ld %4ld %5ld | %9ld | %6ld %10.3g %9.2g | %6ld %6ld %9.2g "
                               "%3ld\n",
                               all.pixels, all.fluid, all.fluidDiffer, all.tileDiffer, all.tableWrong, all.infoWrong,
                               all.jumpsDiffer, all.levelDiffer, all.psiFar, all.psiMaxPx, all.wMaxRel, all.coverDiffer,
                               all.msaaDiffer, all.pixels ? all.coverSum / all.pixels : 0.0, all.nan);
        r << "\n== files ==\n"
             "window.png          what the window shows\n"
             "window_lines.png    the window's own grid + lines of that frame (data area, before the axes)\n"
             "gpu.png             the card's lines (shader into a float picture, the window's dpr)\n"
             "gpu_like_window.png the card's lines drawn exactly like the window's (its samples, its origin)\n"
             "cpu.png             the C++ twin's lines (what the tests check against the physics)\n"
             "diff.png            red: the card differs (or read other data) / orange: only the window-like copy /\n"
             "                    blue: psi off by > 0.25 px; green dashes: the tiles' borders\n"
             "mismatches.csv      up to 25 differing pixels per tile with every value (card and CPU)\n"
             "frame.json          the frame as given to the card (the server rebuilds the same picture from it)\n"
             "scene.pflow         the scene with this view\n";
    }
    rep.ran = true;
    rep.summary = verdict.join(QLatin1Char('\n'));
    rep.summary += QStringLiteral("\n\n%1 pixels compared: %2 differ in coverage, %3 in the window-like copy; ψ off "
                                  "by more than %4 px at %5; data read wrong at %6.")
                       .arg(all.pixels)
                       .arg(all.coverDiffer)
                       .arg(all.msaaDiffer)
                       .arg(PSI_PX)
                       .arg(all.psiFar)
                       .arg(all.tableWrong + all.infoWrong + all.tileDiffer);
    update();
    return rep;
}

}  // namespace flowy::plot
