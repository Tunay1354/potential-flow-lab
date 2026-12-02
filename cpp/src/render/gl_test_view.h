// gl_test_view.h — V2-02's check that the graphics card path works: an OpenGL 3.3 view that draws a lifting cylinder
// per pixel in a shader (streamlines = ψ contours, the method of Flowy 2.0) and redraws as fast as the screen shows
// frames, with a frame counter. It reports the OpenGL version / graphics card and the measured fps.
#pragma once

#include <QElapsedTimer>
#include <QOpenGLExtraFunctions>
#include <QOpenGLWidget>

#include <deque>
#include <memory>

class QOpenGLShaderProgram;
class QOpenGLVertexArrayObject;

namespace flowy {

class Theme;

struct GpuInfo {
    QString vendor, renderer, version;
    bool ok = false;               // false: no OpenGL 3.3 (the shader could not be built)
    QString error;
};

class GlTestView : public QOpenGLWidget, protected QOpenGLExtraFunctions {
    Q_OBJECT
public:
    explicit GlTestView(QWidget *parent = nullptr);
    ~GlTestView() override;
    void applyTheme(const Theme &theme);
    const GpuInfo &gpuInfo() const { return gpu_; }

    // frames painted in the last second, and the slowest gap between two frames (ms) in that second
    double fps() const;
    double worstFrameMs() const;

signals:
    void gpuReady(const flowy::GpuInfo &info);

protected:
    void initializeGL() override;
    void paintGL() override;

private:
    void noteFrame();

    GpuInfo gpu_;
    std::unique_ptr<QOpenGLShaderProgram> program_;
    std::unique_ptr<QOpenGLVertexArrayObject> vao_;
    QElapsedTimer clock_;
    std::deque<qint64> stamps_;    // ns
    QColor paper_, ink_, body_, edge_;
};

}  // namespace flowy

Q_DECLARE_METATYPE(flowy::GpuInfo)
