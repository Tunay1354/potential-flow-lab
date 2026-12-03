// stream_gl.h — the streamline pass on the GPU (cpp/shaders/streamlines.frag): uploads one frame's set-up
// (plot/stream_field.h: the elements and the level table as float textures) and draws the lines into the current
// viewport, blended over what is there. Used by the plot, and by test_gpu to compare the GPU's picture with the
// shader's C++ twin pixel by pixel.
#pragma once

#include "plot/stream_field.h"

#include <QColor>
#include <QOpenGLExtraFunctions>
#include <QString>

#include <memory>

class QOpenGLShaderProgram;
class QOpenGLVertexArrayObject;

namespace flowy::plot {

QString shaderSource(const char *name);          // ":/shaders/<name>"

class StreamRenderer {
public:
    StreamRenderer();
    ~StreamRenderer();
    // in a current OpenGL 3.3 context; false (and the compiler's message) if the shader cannot be built
    bool init(QString &error);
    void release();                              // (context current) the GPU objects
    // the viewport (device px, GL: y from the bottom) must be the data area; areaW / areaH = its logical size
    void draw(const StreamFrame &f, int vx, int vy, float areaW, float areaH, float dpr, const QColor &colour);

private:
    QOpenGLExtraFunctions *gl_ = nullptr;
    std::unique_ptr<QOpenGLShaderProgram> prog_;
    std::unique_ptr<QOpenGLVertexArrayObject> vao_;
    GLuint elemTex_ = 0, tableTex_ = 0;
};

}  // namespace flowy::plot
