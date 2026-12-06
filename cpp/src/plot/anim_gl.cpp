#include "plot/anim_gl.h"

#include "plot/stream_gl.h"

#include <QOpenGLContext>
#include <QOpenGLShaderProgram>
#include <QOpenGLVertexArrayObject>
#include <QVector2D>
#include <QVector4D>

#include <algorithm>

#ifndef GL_CLAMP_TO_BORDER
#define GL_CLAMP_TO_BORDER 0x812D
#endif
#ifndef GL_TEXTURE_BORDER_COLOR
#define GL_TEXTURE_BORDER_COLOR 0x1004
#endif
#ifndef GL_RGBA16F
#define GL_RGBA16F 0x881A
#endif
#ifndef GL_MAX
#define GL_MAX 0x8008
#endif

namespace flowy::plot {

namespace {
// one piece = two triangles: the corners (end, side)
const float CORNERS[12] = {0, -1, 1, -1, 1, 1, 0, -1, 1, 1, 0, 1};

std::unique_ptr<QOpenGLShaderProgram> program(const char *vert, const char *frag, QString &error) {
    auto p = std::make_unique<QOpenGLShaderProgram>();
    const bool ok = p->addShaderFromSourceCode(QOpenGLShader::Vertex, shaderSource(vert)) &&
                    p->addShaderFromSourceCode(QOpenGLShader::Fragment, shaderSource(frag)) && p->link();
    if (!ok)
        error += QString::fromLatin1(frag) + QStringLiteral(": ") + p->log().trimmed() + QLatin1Char('\n');
    return p;
}
}  // namespace

AnimRenderer::AnimRenderer() = default;

AnimRenderer::~AnimRenderer() = default;   // (release() is called while the context is current)

bool AnimRenderer::init(QString &error) {
    gl_ = QOpenGLContext::currentContext()->extraFunctions();
    const int before = int(error.size());
    seg_ = program("anim_seg.vert", "anim_seg.frag", error);
    fade_ = program("fullscreen.vert", "anim_fade.frag", error);
    present_ = program("fullscreen.vert", "anim_present.frag", error);
    vao_ = std::make_unique<QOpenGLVertexArrayObject>();
    vao_->create();
    gl_->glGenBuffers(1, &corners_);
    gl_->glBindBuffer(GL_ARRAY_BUFFER, corners_);
    gl_->glBufferData(GL_ARRAY_BUFFER, sizeof(CORNERS), CORNERS, GL_STATIC_DRAW);
    gl_->glGenBuffers(1, &stream_);
    gl_->glGenBuffers(1, &pieceBuf_);
    gl_->glBindBuffer(GL_ARRAY_BUFFER, 0);
    return int(error.size()) == before;
}

void AnimRenderer::release() {
    if (gl_) {
        for (Picture &p : trail_)
            free(p);
        free(pulse_);
        gl_->glDeleteBuffers(1, &corners_);
        gl_->glDeleteBuffers(1, &stream_);
        gl_->glDeleteBuffers(1, &pieceBuf_);
    }
    corners_ = stream_ = pieceBuf_ = 0;
    streamBytes_ = 0;
    pieceCount_ = 0;
    trailValid_ = false;
    vao_.reset();
    seg_.reset();
    fade_.reset();
    present_.reset();
    gl_ = nullptr;
}

void AnimRenderer::free(Picture &p) {
    if (p.fbo)
        gl_->glDeleteFramebuffers(1, &p.fbo);
    if (p.tex)
        gl_->glDeleteTextures(1, &p.tex);
    p = {};
}

void AnimRenderer::ensure(Picture &p, int w, int h) {
    if (p.tex && p.w == w && p.h == h)
        return;
    free(p);
    gl_->glGenTextures(1, &p.tex);
    gl_->glBindTexture(GL_TEXTURE_2D, p.tex);
    // (Qt's own drawing may leave pixel-unpack state behind: the defaults for this upload, V2-06d)
    gl_->glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    gl_->glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    gl_->glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, w, h, 0, GL_RGBA, GL_FLOAT, nullptr);
    gl_->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    gl_->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    gl_->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_BORDER);
    gl_->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_BORDER);
    const float border[4] = {0, 0, 0, 0};
    gl_->glTexParameterfv(GL_TEXTURE_2D, GL_TEXTURE_BORDER_COLOR, border);
    gl_->glBindTexture(GL_TEXTURE_2D, 0);
    gl_->glGenFramebuffers(1, &p.fbo);
    gl_->glBindFramebuffer(GL_FRAMEBUFFER, p.fbo);
    gl_->glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, p.tex, 0);
    p.w = w;
    p.h = h;
    gl_->glClearColor(0, 0, 0, 0);
    gl_->glClear(GL_COLOR_BUFFER_BIT);
}

void AnimRenderer::bind(const Picture &p) {
    gl_->glBindFramebuffer(GL_FRAMEBUFFER, p.fbo);
    gl_->glViewport(0, 0, p.w, p.h);
    for (GLenum cap : {GL_SCISSOR_TEST, GL_DEPTH_TEST, GL_STENCIL_TEST, GL_CULL_FACE})
        gl_->glDisable(cap);
}

void AnimRenderer::clearTrails() { trailValid_ = false; }

void AnimRenderer::trails(int w, int h, const Rect &view, float keep, float eps) {
    Picture &old = trail_[cur_];
    Picture &now = trail_[1 - cur_];
    ensure(now, w, h);
    bind(now);
    float rx = 1, ry = 1, ox = 0, oy = 0;
    Rect shows = view;
    const bool same = trailValid_ && old.w == w && old.h == h && trailView_ == view;
    const bool carry = trailValid_ && old.tex &&
                       (same || carryMap(trailView_, old.w, old.h, view, w, h, rx, ry, ox, oy, shows));
    if (same) {
        rx = ry = 1.0f;
        ox = oy = 0.0f;
        shows = trailView_;
    }
    gl_->glDisable(GL_BLEND);
    if (!carry) {
        gl_->glClearColor(0, 0, 0, 0);
        gl_->glClear(GL_COLOR_BUFFER_BIT);
        shows = view;
    } else {
        fade_->bind();
        fade_->setUniformValue("u_src", 0);
        fade_->setUniformValue("u_srcSize", QVector2D(float(old.w), float(old.h)));
        fade_->setUniformValue("u_ratio", QVector2D(rx, ry));
        fade_->setUniformValue("u_off", QVector2D(ox, oy));
        fade_->setUniformValue("u_keep", keep);
        fade_->setUniformValue("u_eps", eps);
        gl_->glActiveTexture(GL_TEXTURE0);
        gl_->glBindTexture(GL_TEXTURE_2D, old.tex);
        {
            QOpenGLVertexArrayObject::Binder b(vao_.get());
            gl_->glDrawArrays(GL_TRIANGLES, 0, 3);
        }
        gl_->glBindTexture(GL_TEXTURE_2D, 0);
        fade_->release();
    }
    cur_ = 1 - cur_;
    trailValid_ = true;
    trailView_ = shows;
}

void AnimRenderer::particles(const std::vector<float> &segs, const AnimPalette &pal, float radius) {
    const int n = int(segs.size() / ANIM_SEG_FLOATS);
    if (n == 0 || !trailValid_)
        return;
    gl_->glBindBuffer(GL_ARRAY_BUFFER, stream_);
    const size_t bytes = size_t(n) * ANIM_SEG_FLOATS * sizeof(float);
    if (bytes > streamBytes_) {
        gl_->glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(bytes), segs.data(), GL_STREAM_DRAW);
        streamBytes_ = bytes;
    } else {
        gl_->glBufferSubData(GL_ARRAY_BUFFER, 0, GLsizeiptr(bytes), segs.data());
    }
    gl_->glBindBuffer(GL_ARRAY_BUFFER, 0);
    drawPieces(stream_, n, trail_[cur_], PieceMap{}, pal, radius, false, false, 0.0f, 0.0f);
}

void AnimRenderer::setPieces(const std::vector<float> &pieces) {
    pieceCount_ = int(pieces.size() / ANIM_SEG_FLOATS);
    gl_->glBindBuffer(GL_ARRAY_BUFFER, pieceBuf_);
    gl_->glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(std::max<size_t>(pieces.size(), 1) * sizeof(float)),
                      pieces.empty() ? nullptr : pieces.data(), GL_STATIC_DRAW);
    gl_->glBindBuffer(GL_ARRAY_BUFFER, 0);
}

void AnimRenderer::pulses(int w, int h, const PieceMap &map, const AnimPalette &pal, float radius, float t, float len,
                          const LevelRule &rule) {
    ensure(pulse_, w, h);
    bind(pulse_);
    gl_->glClearColor(0, 0, 0, 0);
    gl_->glClear(GL_COLOR_BUFFER_BIT);
    drawPieces(pieceBuf_, pieceCount_, pulse_, map, pal, radius, true, true, t, len, rule);
}

void AnimRenderer::drawPieces(GLuint buffer, int count, const Picture &target, const PieceMap &map,
                              const AnimPalette &pal, float radius, bool maxBlend, bool pulse, float t, float len,
                              const LevelRule &rule) {
    if (count <= 0 || !buffer || !target.fbo)
        return;
    bind(target);
    gl_->glEnable(GL_BLEND);
    if (maxBlend) {                              // overlapping round ends of one line do not darken
        gl_->glBlendEquation(GL_MAX);
        gl_->glBlendFunc(GL_ONE, GL_ONE);
    } else {
        gl_->glBlendEquation(GL_FUNC_ADD);
        gl_->glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    }
    seg_->bind();
    seg_->setUniformValue("u_size", QVector2D(float(target.w), float(target.h)));
    seg_->setUniformValue("u_off", QVector2D(map.offX, map.offY));
    seg_->setUniformValue("u_scale", QVector2D(map.scaleX, map.scaleY));
    seg_->setUniformValue("u_radius", radius);
    QVector4D colours[ANIM_BINS];
    for (int k = 0; k < ANIM_BINS; ++k) {
        const auto &c = pal.rgba[size_t(k)];
        colours[k] = QVector4D(c[0], c[1], c[2], c[3]);
    }
    seg_->setUniformValueArray("u_pal", colours, ANIM_BINS);
    seg_->setUniformValue("u_pulse", pulse ? 1 : 0);
    seg_->setUniformValue("u_t", t);
    seg_->setUniformValue("u_len", len);
    seg_->setUniformValue("u_rule", rule.on ? 1 : 0);
    seg_->setUniformValue("u_smin", rule.smin);
    seg_->setUniformValue("u_upp", rule.upp);
    seg_->setUniformValue("u_q", rule.q);
    seg_->setUniformValue("u_base", rule.base);
    seg_->setUniformValue("u_invN", rule.invN);
    seg_->setUniformValue("u_floor", rule.floor);
    seg_->setUniformValue("u_shift0", rule.shift0);
    {
        QOpenGLVertexArrayObject::Binder b(vao_.get());
        gl_->glBindBuffer(GL_ARRAY_BUFFER, corners_);
        gl_->glEnableVertexAttribArray(0);
        gl_->glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 2 * sizeof(float), nullptr);
        gl_->glVertexAttribDivisor(0, 0);
        gl_->glBindBuffer(GL_ARRAY_BUFFER, buffer);
        const GLsizei stride = ANIM_SEG_FLOATS * sizeof(float);
        gl_->glEnableVertexAttribArray(1);
        gl_->glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, stride, nullptr);
        gl_->glVertexAttribDivisor(1, 1);
        gl_->glEnableVertexAttribArray(2);
        gl_->glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<const void *>(4 * sizeof(float)));
        gl_->glVertexAttribDivisor(2, 1);
        gl_->glEnableVertexAttribArray(3);
        gl_->glVertexAttribPointer(3, 2, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<const void *>(6 * sizeof(float)));
        gl_->glVertexAttribDivisor(3, 1);
        gl_->glDrawArraysInstanced(GL_TRIANGLES, 0, 6, count);
        gl_->glVertexAttribDivisor(1, 0);
        gl_->glVertexAttribDivisor(2, 0);
        gl_->glVertexAttribDivisor(3, 0);
        for (GLuint loc : {0u, 1u, 2u, 3u})
            gl_->glDisableVertexAttribArray(loc);
        gl_->glBindBuffer(GL_ARRAY_BUFFER, 0);
    }
    seg_->release();
    gl_->glBlendEquation(GL_FUNC_ADD);
    gl_->glDisable(GL_BLEND);
}

void AnimRenderer::present(Kind kind, int vx, int vy, int vw, int vh, GLuint fbo, GLuint mask, float maskPartX,
                           float maskPartY) {
    const Picture &p = kind == Kind::Trails ? trail_[cur_] : pulse_;
    if (!p.tex || (kind == Kind::Trails && !trailValid_))
        return;
    gl_->glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    gl_->glViewport(vx, vy, vw, vh);
    gl_->glEnable(GL_BLEND);
    gl_->glBlendEquation(GL_FUNC_ADD);
    gl_->glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);      // (premultiplied)
    present_->bind();
    present_->setUniformValue("u_tex", 0);
    present_->setUniformValue("u_origin", QVector2D(float(vx), float(vy)));
    present_->setUniformValue("u_size", QVector2D(float(p.w), float(p.h)));
    present_->setUniformValue("u_useMask", mask ? 1 : 0);
    present_->setUniformValue("u_mask", 1);
    present_->setUniformValue("u_maskPart", QVector2D(maskPartX, maskPartY));
    gl_->glActiveTexture(GL_TEXTURE1);
    gl_->glBindTexture(GL_TEXTURE_2D, mask);
    gl_->glActiveTexture(GL_TEXTURE0);
    gl_->glBindTexture(GL_TEXTURE_2D, p.tex);
    {
        QOpenGLVertexArrayObject::Binder b(vao_.get());
        gl_->glDrawArrays(GL_TRIANGLES, 0, 3);
    }
    gl_->glBindTexture(GL_TEXTURE_2D, 0);
    gl_->glActiveTexture(GL_TEXTURE1);
    gl_->glBindTexture(GL_TEXTURE_2D, 0);
    gl_->glActiveTexture(GL_TEXTURE0);
    present_->release();
    gl_->glDisable(GL_BLEND);
}

bool AnimRenderer::read(Kind kind, AnimPicture &out) {
    const Picture &p = kind == Kind::Trails ? trail_[cur_] : pulse_;
    if (!p.fbo)
        return false;
    out.resize(p.w, p.h);
    gl_->glBindFramebuffer(GL_FRAMEBUFFER, p.fbo);
    gl_->glPixelStorei(GL_PACK_ALIGNMENT, 4);
    gl_->glReadPixels(0, 0, p.w, p.h, GL_RGBA, GL_FLOAT, out.px.data());
    return true;
}

}  // namespace flowy::plot
