#include "plot/stream_gl.h"

#include <QFile>
#include <QOpenGLContext>
#include <QOpenGLShaderProgram>
#include <QOpenGLVertexArrayObject>
#include <QVector2D>
#include <QVector3D>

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
    vao_ = std::make_unique<QOpenGLVertexArrayObject>();
    vao_->create();
    gl_->glGenTextures(1, &elemTex_);
    gl_->glGenTextures(1, &tableTex_);
    for (GLuint tex : {elemTex_, tableTex_}) {
        gl_->glBindTexture(GL_TEXTURE_2D, tex);
        gl_->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        gl_->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        gl_->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        gl_->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    }
    gl_->glBindTexture(GL_TEXTURE_2D, 0);
    return ok;
}

void StreamRenderer::release() {
    if (gl_) {
        gl_->glDeleteTextures(1, &elemTex_);
        gl_->glDeleteTextures(1, &tableTex_);
    }
    vao_.reset();
    prog_.reset();
    gl_ = nullptr;
}

void StreamRenderer::draw(const StreamFrame &f, int vx, int vy, float areaW, float areaH, float dpr,
                          const QColor &colour) {
    if (!gl_ || !prog_ || !prog_->isLinked() || !f.draw)
        return;
    gl_->glActiveTexture(GL_TEXTURE0);
    gl_->glBindTexture(GL_TEXTURE_2D, elemTex_);
    gl_->glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    gl_->glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA32F, 4 * f.count, 1, 0, GL_RGBA, GL_FLOAT, f.elements.data());
    gl_->glActiveTexture(GL_TEXTURE1);
    gl_->glBindTexture(GL_TEXTURE_2D, tableTex_);
    gl_->glTexImage2D(GL_TEXTURE_2D, 0, GL_R32F, STREAM_LEVELS, 1, 0, GL_RED, GL_FLOAT, f.table.data());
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
    prog_->setUniformValue("u_q", f.q);
    prog_->setUniformValue("u_base", f.base);
    prog_->setUniformValue("u_smin", f.sminPx);
    prog_->setUniformValue("u_floor", f.slowFloor);
    prog_->setUniformValue("u_width", f.lineWidthPx);
    prog_->setUniformValue("u_color", QVector3D(float(colour.redF()), float(colour.greenF()), float(colour.blueF())));
    {
        QOpenGLVertexArrayObject::Binder bind(vao_.get());
        gl_->glDrawArrays(GL_TRIANGLES, 0, 3);
    }
    prog_->release();
    gl_->glDisable(GL_BLEND);
    gl_->glActiveTexture(GL_TEXTURE1);
    gl_->glBindTexture(GL_TEXTURE_2D, 0);
    gl_->glActiveTexture(GL_TEXTURE0);
    gl_->glBindTexture(GL_TEXTURE_2D, 0);
}

}  // namespace flowy::plot
