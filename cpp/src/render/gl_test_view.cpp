#include "render/gl_test_view.h"

#include "theme/theme.h"

#include <QOpenGLShaderProgram>
#include <QOpenGLVertexArrayObject>

#include <algorithm>

namespace flowy {

namespace {

// one triangle that covers the whole view (no vertex buffer: the corners come from gl_VertexID)
const char *VERTEX = R"(#version 330 core
void main() {
    vec2 p = vec2((gl_VertexID == 1) ? 3.0 : -1.0, (gl_VertexID == 2) ? 3.0 : -1.0);
    gl_Position = vec4(p, 0.0, 1.0);
}
)";

// A lifting cylinder (U = 1, R = 1) drawn per pixel: ψ = U y (1 − R²/r²) − Γ/(2π) ln r; streamlines are the lines
// ψ = k Δψ, drawn with a width of ~1.3 px whatever the zoom (fwidth = how much ψ/Δψ changes across one pixel).
const char *FRAGMENT = R"(#version 330 core
out vec4 frag;
uniform vec2 u_size;
uniform float u_time;
uniform vec3 u_paper, u_ink, u_body, u_edge;
const float PI = 3.14159265358979;
void main() {
    float scale = 2.6 / (0.5 * u_size.y);                 // the view shows y in [-2.6, 2.6]
    vec2 p = (gl_FragCoord.xy - 0.5 * u_size) * scale;
    float a = 0.30 * sin(0.37 * u_time);                  // the free stream turns slowly
    vec2 q = mat2(cos(a), sin(a), -sin(a), cos(a)) * p;
    float r2 = dot(q, q);
    float gamma = 4.0 * PI * 1.25 * sin(0.53 * u_time);   // Γ swings past 4πUR: stagnation points leave the body
    float psi = q.y * (1.0 - 1.0 / r2) - gamma / (4.0 * PI) * log(r2);
    float f = psi / 0.22;
    float d = abs(fract(f + 0.5) - 0.5);
    float w = max(fwidth(f), 1e-6);
    float line = 1.0 - smoothstep(0.35 * w, 1.0 * w, d);
    vec3 col = (r2 < 1.0) ? u_body : mix(u_paper, u_ink, 0.85 * line);
    float rr = sqrt(r2);
    float edge = 1.0 - smoothstep(0.6, 1.4, abs(rr - 1.0) / scale);
    col = mix(col, u_edge, edge);
    frag = vec4(col, 1.0);
}
)";

QVector3D rgb(const QColor &c) {
    return QVector3D(float(c.redF()), float(c.greenF()), float(c.blueF()));
}

}  // namespace

GlTestView::GlTestView(QWidget *parent) : QOpenGLWidget(parent) {
    qRegisterMetaType<flowy::GpuInfo>();
    clock_.start();
    // redraw as soon as the last frame is on screen: the frame rate is then the screen's (vsync)
    connect(this, &QOpenGLWidget::frameSwapped, this, [this] {
        noteFrame();
        update();
    });
}

GlTestView::~GlTestView() {
    makeCurrent();
    vao_.reset();
    program_.reset();
    doneCurrent();
}

void GlTestView::applyTheme(const Theme &theme) {
    paper_ = theme.color("plot_bg");
    ink_ = theme.color("streamline");
    body_ = theme.color("body_fill");
    edge_ = theme.color("body_edge");
    update();
}

void GlTestView::initializeGL() {
    initializeOpenGLFunctions();
    auto str = [this](GLenum e) {
        const GLubyte *s = glGetString(e);
        return s ? QString::fromLatin1(reinterpret_cast<const char *>(s)) : QString();
    };
    gpu_.vendor = str(GL_VENDOR);
    gpu_.renderer = str(GL_RENDERER);
    gpu_.version = str(GL_VERSION);
    program_ = std::make_unique<QOpenGLShaderProgram>();
    gpu_.ok = program_->addShaderFromSourceCode(QOpenGLShader::Vertex, VERTEX)
              && program_->addShaderFromSourceCode(QOpenGLShader::Fragment, FRAGMENT) && program_->link();
    if (!gpu_.ok)
        gpu_.error = program_->log().trimmed();
    vao_ = std::make_unique<QOpenGLVertexArrayObject>();
    vao_->create();
    emit gpuReady(gpu_);
}

void GlTestView::paintGL() {
    const qreal dpr = devicePixelRatioF();
    glViewport(0, 0, int(width() * dpr), int(height() * dpr));
    glClearColor(float(paper_.redF()), float(paper_.greenF()), float(paper_.blueF()), 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    if (!gpu_.ok)
        return;
    program_->bind();
    program_->setUniformValue("u_size", QVector2D(float(width() * dpr), float(height() * dpr)));
    program_->setUniformValue("u_time", float(clock_.nsecsElapsed() * 1e-9));
    program_->setUniformValue("u_paper", rgb(paper_));
    program_->setUniformValue("u_ink", rgb(ink_));
    program_->setUniformValue("u_body", rgb(body_));
    program_->setUniformValue("u_edge", rgb(edge_));
    QOpenGLVertexArrayObject::Binder bind(vao_.get());
    glDrawArrays(GL_TRIANGLES, 0, 3);
    program_->release();
}

void GlTestView::noteFrame() {
    const qint64 now = clock_.nsecsElapsed();
    stamps_.push_back(now);
    while (!stamps_.empty() && now - stamps_.front() > 2'000'000'000LL)
        stamps_.pop_front();
}

double GlTestView::fps() const {
    const qint64 now = clock_.nsecsElapsed();
    return double(std::count_if(stamps_.begin(), stamps_.end(),
                                [now](qint64 t) { return now - t <= 1'000'000'000LL; }));
}

double GlTestView::worstFrameMs() const {
    const qint64 now = clock_.nsecsElapsed();
    qint64 worst = 0;
    for (size_t i = 1; i < stamps_.size(); ++i)
        if (now - stamps_[i] <= 1'000'000'000LL)
            worst = std::max(worst, stamps_[i] - stamps_[i - 1]);
    return worst * 1e-6;
}

}  // namespace flowy
