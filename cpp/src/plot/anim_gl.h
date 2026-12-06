// anim_gl.h — the animation pictures on the GPU (V2-17; 1.x app/canvas/gl_animation.py): Particles' fading trails and
// Pulses' lit pieces, each drawn into its own picture (RGBA16F, the data area in device pixels) and laid over the plot
// after the streamlines (cpp/shaders/anim_*). The processor only says where the pieces are; for Pulses the pieces are
// sent once (when the lines change), every frame only the time. The C++ twin of every step: plot/anim_raster.h.
#pragma once

#include "plot/anim_raster.h"

#include <QOpenGLExtraFunctions>
#include <QString>

#include <memory>

class QOpenGLShaderProgram;
class QOpenGLVertexArrayObject;

namespace flowy::plot {

class AnimRenderer {
public:
    AnimRenderer();
    ~AnimRenderer();
    // in a current OpenGL 3.3 context; false (and the compiler's message) if a program cannot be built
    bool init(QString &error);
    void release();                              // (context current) the GPU objects

    // Particles: this frame's trails picture (w × h device px of `view`): last frame's faded by keep / eps; carried
    // to its new place when the view or size changed (a zoom of more than 2× starts empty, as 1.x)
    void trails(int w, int h, const Rect &view, float keep, float eps);
    void clearTrails();                          // (next frame starts empty)
    void particles(const std::vector<float> &segs, const AnimPalette &pal, float radius);   // over the trails
    // Pulses: the pieces (ANIM_SEG_FLOATS each, attr = phase) stay on the card until the next setPieces
    void setPieces(const std::vector<float> &pieces);
    int pieces() const { return pieceCount_; }
    void pulses(int w, int h, const PieceMap &map, const AnimPalette &pal, float radius, float t, float len,
                const LevelRule &rule = {});

    enum class Kind { Trails, Pulses };
    // the picture over the framebuffer `fbo` at the viewport vx, vy, vw, vh (the data area, device px)
    // mask (Pulses): a texture whose alpha in its lower-left maskPart says where they may show (0: none)
    void present(Kind kind, int vx, int vy, int vw, int vh, GLuint fbo, GLuint mask = 0, float maskPartX = 1.0f,
                 float maskPartY = 1.0f);
    bool read(Kind kind, AnimPicture &out);      // (tests) the picture back, row 0 = bottom

private:
    struct Picture {
        GLuint tex = 0, fbo = 0;
        int w = 0, h = 0;
    };
    void ensure(Picture &p, int w, int h);
    void free(Picture &p);
    void bind(const Picture &p);
    void drawPieces(GLuint buffer, int count, const Picture &target, const PieceMap &map, const AnimPalette &pal,
                    float radius, bool maxBlend, bool pulse, float t, float len, const LevelRule &rule = {});

    QOpenGLExtraFunctions *gl_ = nullptr;
    std::unique_ptr<QOpenGLShaderProgram> seg_, fade_, present_;
    std::unique_ptr<QOpenGLVertexArrayObject> vao_;
    GLuint corners_ = 0, stream_ = 0, pieceBuf_ = 0;
    size_t streamBytes_ = 0;
    int pieceCount_ = 0;
    Picture trail_[2];                           // ping-pong: last frame's and this frame's
    int cur_ = 0;
    bool trailValid_ = false;
    Rect trailView_;
    Picture pulse_;
};

}  // namespace flowy::plot
