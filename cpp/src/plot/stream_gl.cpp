#include "plot/stream_gl.h"

#include <QFile>
#include <QOpenGLFramebufferObject>
#include <QOpenGLContext>
#include <QOpenGLShaderProgram>
#include <QOpenGLVertexArrayObject>
#include <QVector2D>
#include <QVector3D>
#include <QVector4D>

#include <algorithm>
#include <cmath>

namespace flowy::plot {

QString shaderSource(const char *name) {
    QFile f(QStringLiteral(":/shaders/") + QString::fromLatin1(name));
    return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString();
}

StreamRenderer::StreamRenderer() = default;

StreamRenderer::~StreamRenderer() = default;   // (release() is called while the context is current)

bool StreamRenderer::init(QString &error) {
    gl_ = QOpenGLContext::currentContext()->extraFunctions();
    prog_ = std::make_unique<QOpenGLShaderProgram>();
    const bool ok = prog_->addShaderFromSourceCode(QOpenGLShader::Vertex, shaderSource("fullscreen.vert"))
                    && prog_->addShaderFromSourceCode(QOpenGLShader::Fragment, shaderSource("streamlines.frag"))
                    && prog_->link();
    if (!ok)
        error += QStringLiteral("streamlines.frag: ") + prog_->log().trimmed() + QLatin1Char('\n');
    upscale_ = std::make_unique<QOpenGLShaderProgram>();
    const bool up = upscale_->addShaderFromSourceCode(QOpenGLShader::Vertex, shaderSource("fullscreen.vert"))
                    && upscale_->addShaderFromSourceCode(QOpenGLShader::Fragment, shaderSource("upscale.frag"))
                    && upscale_->link();
    if (!up)
        error += QStringLiteral("upscale.frag: ") + upscale_->log().trimmed() + QLatin1Char('\n');
    vao_ = std::make_unique<QOpenGLVertexArrayObject>();
    vao_->create();
    gl_->glGenTextures(1, &elemTex_);
    gl_->glGenTextures(1, &tableTex_);
    gl_->glGenTextures(1, &tileTex_);
    gl_->glGenTextures(1, &elemTexB_);
    gl_->glGenTextures(1, &tableTexB_);
    gl_->glGenTextures(1, &tileTexB_);
    for (GLuint tex : {elemTex_, tableTex_, tileTex_, elemTexB_, tableTexB_, tileTexB_}) {
        gl_->glBindTexture(GL_TEXTURE_2D, tex);
        gl_->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        gl_->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        gl_->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        gl_->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    }
    gl_->glBindTexture(GL_TEXTURE_2D, 0);
    return ok && up;
}

void StreamRenderer::release() {
    if (gl_) {
        gl_->glDeleteTextures(1, &elemTex_);
        gl_->glDeleteTextures(1, &tableTex_);
        gl_->glDeleteTextures(1, &tileTex_);
        gl_->glDeleteTextures(1, &elemTexB_);
        gl_->glDeleteTextures(1, &tableTexB_);
        gl_->glDeleteTextures(1, &tileTexB_);
    }
    small_.reset();
    vao_.reset();
    prog_.reset();
    upscale_.reset();
    gl_ = nullptr;
}

namespace {
QVector3D vec3(const Rgbf &c) { return QVector3D(c[0], c[1], c[2]); }
Rgbf rgbf(const QColor &c) { return {float(c.redF()), float(c.greenF()), float(c.blueF())}; }
}  // namespace

void StreamRenderer::draw(const StreamFrame &f, int vx, int vy, float areaW, float areaH, float dpr,
                          const QColor &colour, float minLinePx, int debug) {
    FieldFrame ff;
    ff.psi = f;
    FieldStyle style;
    style.streamline = rgbf(colour);
    draw(ff, style, vx, vy, areaW, areaH, dpr, minLinePx, debug);
}

void StreamRenderer::draw(const FieldFrame &ff, const FieldStyle &style, int vx, int vy, float areaW, float areaH,
                          float dpr, float minLinePx, int debug) {
    const StreamFrame &f = ff.psi;
    if (!gl_ || !prog_ || !prog_->isLinked() || !f.draw)
        return;
    const bool phi = ff.phi.draw && (ff.phiLines || ff.arrows) && debug == 0;   // (frame B set up and used)
    // The upload reads our arrays as they are: the pixel-unpack state that Qt's own drawing (text, icons) may have
    // left in the context — a row length, skipped rows / pixels, a bound unpack buffer — is set to the plain
    // defaults for these calls and put back afterwards (V2-06d: the tiles' tables came out shifted on his PC).
    GLint rowLength = 0, skipRows = 0, skipPixels = 0, alignment = 4, unpackBuffer = 0;
    gl_->glGetIntegerv(GL_UNPACK_ROW_LENGTH, &rowLength);
    gl_->glGetIntegerv(GL_UNPACK_SKIP_ROWS, &skipRows);
    gl_->glGetIntegerv(GL_UNPACK_SKIP_PIXELS, &skipPixels);
    gl_->glGetIntegerv(GL_UNPACK_ALIGNMENT, &alignment);
    gl_->glGetIntegerv(GL_PIXEL_UNPACK_BUFFER_BINDING, &unpackBuffer);
    gl_->glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
    gl_->glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    gl_->glPixelStorei(GL_UNPACK_SKIP_ROWS, 0);
    gl_->glPixelStorei(GL_UNPACK_SKIP_PIXELS, 0);
    gl_->glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    const int nTiles = STREAM_TILES * STREAM_TILES;
    auto upload = [&](const StreamFrame &fr, GLenum unit, GLuint elem, GLuint table, GLuint tile) {
        gl_->glActiveTexture(unit);
        gl_->glBindTexture(GL_TEXTURE_2D, elem);
        gl_->glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA32F, 4 * fr.records, 1, 0, GL_RGBA, GL_FLOAT, fr.elements.data());
        gl_->glActiveTexture(unit + 1);
        gl_->glBindTexture(GL_TEXTURE_2D, table);                     // the tiles' level tables, one after another
        gl_->glTexImage2D(GL_TEXTURE_2D, 0, GL_R32F, STREAM_LEVELS * nTiles, 1, 0, GL_RED, GL_FLOAT, fr.tables.data());
        gl_->glActiveTexture(unit + 2);
        gl_->glBindTexture(GL_TEXTURE_2D, tile);                      // 2 texels per tile
        gl_->glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA32F, 2 * nTiles, 1, 0, GL_RGBA, GL_FLOAT, fr.tiles.data());
    };
    upload(f, GL_TEXTURE0, elemTex_, tableTex_, tileTex_);
    // frame B's samplers always get textures of their own (a sampler without a texture is an error on some cards)
    upload(phi ? ff.phi : f, GL_TEXTURE3, elemTexB_, tableTexB_, tileTexB_);
    gl_->glActiveTexture(GL_TEXTURE0);
    gl_->glPixelStorei(GL_UNPACK_ROW_LENGTH, rowLength);
    gl_->glPixelStorei(GL_UNPACK_SKIP_ROWS, skipRows);
    gl_->glPixelStorei(GL_UNPACK_SKIP_PIXELS, skipPixels);
    gl_->glPixelStorei(GL_UNPACK_ALIGNMENT, alignment);
    gl_->glBindBuffer(GL_PIXEL_UNPACK_BUFFER, GLuint(unpackBuffer));
    gl_->glEnable(GL_BLEND);
    gl_->glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);                 // (premultiplied)
    prog_->bind();
    prog_->setUniformValue("u_origin", QVector2D(float(vx), float(vy)));
    prog_->setUniformValue("u_size", QVector2D(areaW, areaH));
    prog_->setUniformValue("u_dpr", dpr);
    prog_->setUniformValue("u_upp", f.upp);
    prog_->setUniformValue("u_count", f.count);
    prog_->setUniformValue("u_elems", 0);
    prog_->setUniformValue("u_table", 1);
    prog_->setUniformValue("u_tiles", 2);
    prog_->setUniformValue("u_half", QVector2D(f.halfW, f.halfH));
    prog_->setUniformValue("u_tileSize", QVector2D(f.tileW, f.tileH));
    prog_->setUniformValue("u_tilesN", STREAM_TILES);
    prog_->setUniformValue("u_q", f.q);
    prog_->setUniformValue("u_base", f.base);
    prog_->setUniformValue("u_kN", f.kN);
    prog_->setUniformValue("u_jump", float(f.jumpUnit));
    prog_->setUniformValue("u_jumpWhole", f.jumpsWhole ? 1 : 0);
    prog_->setUniformValue("u_smin", f.sminPx);
    prog_->setUniformValue("u_floor", f.slowFloor);
    prog_->setUniformValue("u_errPsi", f.errPsi);
    prog_->setUniformValue("u_errW", f.errW);
    prog_->setUniformValue("u_truncK", f.truncK);
    prog_->setUniformValue("u_width", f.lineWidthPx);
    prog_->setUniformValue("u_minLine", minLinePx);
    prog_->setUniformValue("u_color", vec3(style.streamline));
    prog_->setUniformValue("u_lineAlpha", style.streamlineAlpha);
    // V2-07: the layers, frame B (φ), the map
    const bool map = ff.map != MapKind::None && debug == 0;
    prog_->setUniformValue("u_layers", (ff.streamlines || debug != 0 ? 1 : 0) | (phi && ff.phiLines ? 2 : 0)
                                           | (phi && ff.arrows && ff.streamlines ? 4 : 0));
    const ArrowShape shape = arrowShape(ff.arrow, dpr);
    prog_->setUniformValue("u_arrowK", ff.arrow.k);
    prog_->setUniformValue("u_arrowShift", ff.arrow.shift);
    prog_->setUniformValue("u_arrowHalf", shape.hb);
    prog_->setUniformValue("u_arrowLen", shape.L);
    prog_->setUniformValue("u_arrowInv", shape.inv);
    const StreamFrame &b = phi ? ff.phi : f;
    prog_->setUniformValue("u_countB", b.count);
    prog_->setUniformValue("u_elemsB", 3);
    prog_->setUniformValue("u_tableB", 4);
    prog_->setUniformValue("u_tilesB", 5);
    prog_->setUniformValue("u_qB", b.q);
    prog_->setUniformValue("u_baseB", b.base);
    prog_->setUniformValue("u_kNB", b.kN);
    prog_->setUniformValue("u_jumpB", float(b.jumpUnit));
    prog_->setUniformValue("u_jumpWholeB", b.jumpsWhole ? 1 : 0);
    prog_->setUniformValue("u_errPsiB", b.errPsi);
    prog_->setUniformValue("u_truncKB", b.truncK);
    prog_->setUniformValue("u_phiColor", vec3(style.equipotential));
    prog_->setUniformValue("u_phiWidth", b.lineWidthPx);
    prog_->setUniformValue("u_dashK", ff.dashK);
    prog_->setUniformValue("u_map", map ? int(ff.map) : 0);
    const int bands = map ? int(ff.colours.size()) : 0;
    prog_->setUniformValue("u_bands", bands);
    float edges[MAP_MAX_BANDS + 1] = {};
    QVector3D colours[MAP_MAX_BANDS];
    for (int k = 0; k < bands; ++k)
        colours[k] = vec3(ff.colours[size_t(k)]);
    for (int k = 0; bands > 0 && k <= bands; ++k)
        edges[k] = ff.edges[size_t(k)];
    prog_->setUniformValueArray("u_edges", edges, MAP_MAX_BANDS + 1, 1);
    prog_->setUniformValueArray("u_bandColor", colours, MAP_MAX_BANDS);
    prog_->setUniformValue("u_cpScale", ff.cpScale);
    prog_->setUniformValue("u_mapAlpha", style.mapAlpha);
    prog_->setUniformValue("u_mapLine", QVector4D(style.mapLine[0], style.mapLine[1], style.mapLine[2],
                                                  style.mapLineAlpha));
    prog_->setUniformValue("u_mapLineWidth", style.mapLineWidth);
    prog_->setUniformValue("u_debug", debug);
    if (debug != 0)
        gl_->glDisable(GL_BLEND);                                     // (the values themselves)
    {
        QOpenGLVertexArrayObject::Binder bind(vao_.get());
        gl_->glDrawArrays(GL_TRIANGLES, 0, 3);
    }
    prog_->release();
    gl_->glDisable(GL_BLEND);
    for (GLenum unit : {GL_TEXTURE5, GL_TEXTURE4, GL_TEXTURE3, GL_TEXTURE2, GL_TEXTURE1, GL_TEXTURE0}) {
        gl_->glActiveTexture(unit);
        gl_->glBindTexture(GL_TEXTURE_2D, 0);
    }
}

void StreamRenderer::drawScaled(const FieldFrame &f, const FieldStyle &style, int vx, int vy, int vw, int vh,
                                float areaW, float areaH, float dpr, float scale, GLuint target, bool keep) {
    kept_ = false;
    if ((scale >= 0.999f && !keep) || !upscale_ || !upscale_->isLinked()) {
        gl_->glViewport(vx, vy, vw, vh);
        draw(f, style, vx, vy, areaW, areaH, dpr);
        return;
    }
    scale = std::min(scale, 1.0f);
    const int sw = std::max(1, int(std::ceil(vw * scale))), sh = std::max(1, int(std::ceil(vh * scale)));
    // one picture of the full size, kept while the plot's size stays: the lines go into its lower-left sw × sh
    // (a new picture per scale would stall the GPU every frame)
    if (!small_ || small_->width() != vw || small_->height() != vh) {
        QOpenGLFramebufferObjectFormat ff;
        ff.setInternalTextureFormat(GL_RGBA8);
        small_ = std::make_unique<QOpenGLFramebufferObject>(vw, vh, ff);
        gl_->glBindTexture(GL_TEXTURE_2D, small_->texture());
        gl_->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        gl_->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        gl_->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        gl_->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        gl_->glBindTexture(GL_TEXTURE_2D, 0);
    }
    // 1) the lines into the small picture (its pixels: scale × the device pixels, the same view)
    small_->bind();
    gl_->glViewport(0, 0, sw, sh);
    gl_->glEnable(GL_SCISSOR_TEST);
    gl_->glScissor(0, 0, std::min(vw, sw + 1), std::min(vh, sh + 1));   // (+1: the stretched edge samples clean)
    gl_->glClearColor(0, 0, 0, 0);
    gl_->glClear(GL_COLOR_BUFFER_BIT);
    gl_->glDisable(GL_SCISSOR_TEST);
    // (lines at least 1.2 small pixels wide: thinner ones would come out pale once stretched)
    draw(f, style, 0, 0, areaW, areaH, dpr * float(sw) / float(vw), sw == vw && sh == vh ? 0.0f : 1.2f);
    kept_ = keep;
    keptW_ = vw;
    keptH_ = vh;
    keptSw_ = sw;
    keptSh_ = sh;
    keptScale_ = scale;
    blit(vx, vy, vw, vh, sw, sh, target);
}

GLuint StreamRenderer::drawPicture(const FieldFrame &f, const FieldStyle &style, int vw, int vh, float areaW,
                                   float areaH, float dpr, float scale, float &partX, float &partY) {
    scale = std::clamp(scale, 0.05f, 1.0f);
    const int sw = std::max(1, int(std::ceil(vw * scale))), sh = std::max(1, int(std::ceil(vh * scale)));
    if (!small_ || small_->width() != vw || small_->height() != vh) {
        QOpenGLFramebufferObjectFormat ff;
        ff.setInternalTextureFormat(GL_RGBA8);
        small_ = std::make_unique<QOpenGLFramebufferObject>(vw, vh, ff);
        gl_->glBindTexture(GL_TEXTURE_2D, small_->texture());
        gl_->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        gl_->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        gl_->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        gl_->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        gl_->glBindTexture(GL_TEXTURE_2D, 0);
    }
    small_->bind();
    gl_->glViewport(0, 0, sw, sh);
    gl_->glDisable(GL_SCISSOR_TEST);
    gl_->glClearColor(0, 0, 0, 0);
    gl_->glClear(GL_COLOR_BUFFER_BIT);
    draw(f, style, 0, 0, areaW, areaH, dpr * float(sw) / float(vw), 0.0f);
    kept_ = false;
    partX = float(sw) / float(vw);
    partY = float(sh) / float(vh);
    return small_->texture();
}

bool StreamRenderer::drawKept(int vx, int vy, int vw, int vh, GLuint target) {
    if (!kept_ || !small_ || vw != keptW_ || vh != keptH_)
        return false;
    blit(vx, vy, vw, vh, keptSw_, keptSh_, target);
    return true;
}

void StreamRenderer::blit(int vx, int vy, int vw, int vh, int sw, int sh, GLuint target) {
    // 2) stretched over the data area, blended over the grid
    gl_->glBindFramebuffer(GL_FRAMEBUFFER, target);
    gl_->glViewport(vx, vy, vw, vh);
    gl_->glEnable(GL_BLEND);
    gl_->glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    upscale_->bind();
    upscale_->setUniformValue("u_tex", 0);
    upscale_->setUniformValue("u_origin", QVector2D(float(vx), float(vy)));
    upscale_->setUniformValue("u_size", QVector2D(float(vw), float(vh)));
    upscale_->setUniformValue("u_part", QVector2D(float(sw) / float(vw), float(sh) / float(vh)));
    gl_->glActiveTexture(GL_TEXTURE0);
    gl_->glBindTexture(GL_TEXTURE_2D, small_->texture());
    {
        QOpenGLVertexArrayObject::Binder bind(vao_.get());
        gl_->glDrawArrays(GL_TRIANGLES, 0, 3);
    }
    gl_->glBindTexture(GL_TEXTURE_2D, 0);
    upscale_->release();
    gl_->glDisable(GL_BLEND);
}

}  // namespace flowy::plot
