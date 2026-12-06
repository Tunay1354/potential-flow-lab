// stream_gl.h — the streamline pass on the GPU (cpp/shaders/streamlines.frag): uploads one frame's set-up
// (plot/stream_field.h: the elements and the level table as float textures) and draws the lines into the current
// viewport, blended over what is there. Used by the plot, and by test_gpu to compare the GPU's picture with the
// shader's C++ twin pixel by pixel.
//
// Dynamic resolution (drawScaled): when a frame would take too long (many wall images, a weak graphics card), the
// lines are drawn into a picture of `scale` × the data area's pixels and stretched over it — fewer pixels to compute,
// the same lines a little softer. The plot chooses the scale (plot_widget.cpp) and draws a still frame sharp again.
#pragma once

#include "plot/field_render.h"
#include "plot/stream_field.h"

#include <QColor>
#include <QOpenGLExtraFunctions>
#include <QString>

#include <memory>

class QOpenGLFramebufferObject;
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
    // the viewport (device px, GL: y from the bottom) must be the data area; areaW / areaH = its logical size.
    // Draws the frame's layers (streamlines, φ lines, colour map: plot/field_render.h), blended over what is there.
    // debug 1–3 (Help → Save a GPU report): instead of the lines, each pixel's values of the ψ frame in an RGBA32F
    // target, no blending — 1: (ψ − ψ_ref, w.x, w.y, jumps), 2: (tile, level, table value, tile's series head),
    // 3: (tile's J, 1 / R, offset x, offset y)
    void draw(const FieldFrame &f, const FieldStyle &style, int vx, int vy, float areaW, float areaH, float dpr,
              float minLinePx = 0.0f, int debug = 0);
    // the streamlines alone in `colour` (the tests, the GPU report)
    void draw(const StreamFrame &f, int vx, int vy, float areaW, float areaH, float dpr, const QColor &colour,
              float minLinePx = 0.0f, int debug = 0);
    // the same at scale × the resolution (scale < 1: an offscreen picture, stretched into the viewport vx, vy, vw, vh
    // of the framebuffer `target`); scale >= 1 draws directly
    // keep (V2-17: while an animation runs): the picture is drawn into the offscreen picture also at scale 1 and kept
    // there; drawKept() lays it over the viewport again without computing a pixel
    void drawScaled(const FieldFrame &f, const FieldStyle &style, int vx, int vy, int vw, int vh, float areaW,
                    float areaH, float dpr, float scale, GLuint target, bool keep = false);
    bool drawKept(int vx, int vy, int vw, int vh, GLuint target);   // false: nothing kept for this size
    // the frame into this renderer's own picture (vw × vh, its lower-left `part` drawn at `scale`) and nothing else:
    // the Pulses' mask of the lines drawn now (V2-17a). Leaves that picture's framebuffer bound.
    GLuint drawPicture(const FieldFrame &f, const FieldStyle &style, int vw, int vh, float areaW, float areaH,
                       float dpr, float scale, float &partX, float &partY);
    float keptScale() const { return kept_ ? keptScale_ : 0.0f; }
    void dropKept() { kept_ = false; }

private:
    QOpenGLExtraFunctions *gl_ = nullptr;
    std::unique_ptr<QOpenGLShaderProgram> prog_, upscale_;
    std::unique_ptr<QOpenGLFramebufferObject> small_;
    std::unique_ptr<QOpenGLVertexArrayObject> vao_;
    GLuint elemTex_ = 0, tableTex_ = 0, tileTex_ = 0;
    GLuint elemTexB_ = 0, tableTexB_ = 0, tileTexB_ = 0;   // the φ frame (V2-07)
    bool kept_ = false;                          // small_ holds the last picture (drawn with keep)
    int keptW_ = 0, keptH_ = 0, keptSw_ = 0, keptSh_ = 0;
    float keptScale_ = 0.0f;
    void blit(int vx, int vy, int vw, int vh, int sw, int sh, GLuint target);
};

}  // namespace flowy::plot
