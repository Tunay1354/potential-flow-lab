#include "plot/stream_gl.h"

#include <QFile>
#include <QOpenGLFramebufferObject>
#include <QOpenGLContext>
#include <QOpenGLShaderProgram>
#include <QOpenGLVertexArrayObject>
#include <QVector2D>
#include <QVector3D>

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
    for (GLuint tex : {elemTex_, tableTex_, tileTex_}) {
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
    }
    small_.reset();
    vao_.reset();
    prog_.reset();
    upscale_.reset();
    gl_ = nullptr;
}

void StreamRenderer::draw(const StreamFrame &f, int vx, int vy, float areaW, float areaH, float dpr,
                          const QColor &colour, float minLinePx, int debug) {
    if (!gl_ || !prog_ || !prog_->isLinked() || !f.draw)
        return;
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
    gl_->glActiveTexture(GL_TEXTURE0);
    gl_->glBindTexture(GL_TEXTURE_2D, elemTex_);
    gl_->glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA32F, 4 * f.records, 1, 0, GL_RGBA, GL_FLOAT, f.elements.data());
    const int nTiles = STREAM_TILES * STREAM_TILES;
    gl_->glActiveTexture(GL_TEXTURE1);
    gl_->glBindTexture(GL_TEXTURE_2D, tableTex_);                     // the tiles' level tables, one after another
    gl_->glTexImage2D(GL_TEXTURE_2D, 0, GL_R32F, STREAM_LEVELS * nTiles, 1, 0, GL_RED, GL_FLOAT, f.tables.data());
    gl_->glActiveTexture(GL_TEXTURE2);
    gl_->glBindTexture(GL_TEXTURE_2D, tileTex_);                      // 2 texels per tile
    gl_->glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA32F, 2 * nTiles, 1, 0, GL_RGBA, GL_FLOAT, f.tiles.data());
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
    prog_->setUniformValue("u_width", f.lineWidthPx);
    prog_->setUniformValue("u_minLine", minLinePx);
    prog_->setUniformValue("u_color", QVector3D(float(colour.redF()), float(colour.greenF()), float(colour.blueF())));
    prog_->setUniformValue("u_debug", debug);
    if (debug != 0)
        gl_->glDisable(GL_BLEND);                                     // (the values themselves)
    {
        QOpenGLVertexArrayObject::Binder bind(vao_.get());
        gl_->glDrawArrays(GL_TRIANGLES, 0, 3);
    }
    prog_->release();
    gl_->glDisable(GL_BLEND);
    gl_->glActiveTexture(GL_TEXTURE2);
    gl_->glBindTexture(GL_TEXTURE_2D, 0);
    gl_->glActiveTexture(GL_TEXTURE1);
    gl_->glBindTexture(GL_TEXTURE_2D, 0);
    gl_->glActiveTexture(GL_TEXTURE0);
    gl_->glBindTexture(GL_TEXTURE_2D, 0);
}

void StreamRenderer::drawScaled(const StreamFrame &f, int vx, int vy, int vw, int vh, float areaW, float areaH,
                                float dpr, const QColor &colour, float scale, GLuint target) {
    if (scale >= 0.999f || !upscale_ || !upscale_->isLinked()) {
        gl_->glViewport(vx, vy, vw, vh);
        draw(f, vx, vy, areaW, areaH, dpr, colour);
        return;
    }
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
    draw(f, 0, 0, areaW, areaH, dpr * float(sw) / float(vw), colour, 1.2f);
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
