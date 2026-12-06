#version 330 core
// Animation pieces (V2-17): one instanced quad per line piece (1.x gl_animation.py _SEG_VS). The C++ twin:
// plot/anim_raster.cpp animSegments — keep them in step.
layout(location = 0) in vec2 a_corner;       // x: 0 = start end, 1 = finish end; y: −1 / +1 = the two sides
layout(location = 1) in vec4 a_seg;          // ax, ay, bx, by (stored: pixel = (stored − u_off) · u_scale)
layout(location = 2) in vec2 a_attr;         // speed band (< 0: not drawn), alpha (Pulses: phase)
layout(location = 3) in vec2 a_line;         // Pulses: the line's ψ in level units (< 0: none), |V| (V2-17a)
uniform vec2 u_size;                         // the picture, device px
uniform vec2 u_off;
uniform vec2 u_scale;
uniform float u_radius;                      // half-width, device px
uniform vec4 u_pal[8];                       // r, g, b 0 … 1, alpha 0 … 1
uniform int u_pulse;                         // 1: a_attr.y is the phase, lit while s = fract(u_t − phase) < u_len
uniform float u_t;
uniform float u_len;
// the streamlines' level rule for the view as it is now (anim_raster.h LevelRule; stream_field.cpp streamProbe)
uniform int u_rule;
uniform float u_smin, u_upp, u_q, u_base, u_invN, u_floor;
uniform int u_shift0;
out vec4 v_color;

float lineWeight(float xLine, float speed) {
    if (u_rule == 0 || xLine < 0.0)
        return 1.0;
    float v = speed * u_invN;
    if (!(v > 0.0))
        return 0.0;
    float sp = max(v, u_floor);
    float lev = log2(u_smin * u_upp * sp / u_q) - u_base;
    float l0 = floor(lev), frac = lev - l0;
    int m1 = clamp(int(l0) + 1, 0, 255);
    float x = xLine * exp2(float(u_shift0 - m1));
    float k = floor(x + 0.5);
    if (abs(x - k) > 0.02)
        return 0.0;
    float w = 1.0;
    if (k - 2.0 * floor(k * 0.5) != 0.0) {                  // an odd line: faded as the plot fades it
        float g = clamp((frac - 0.35) / 0.65, 0.0, 1.0);
        w = 1.0 - g * g * (3.0 - 2.0 * g);
    }
    return w * clamp(2.0 * v / u_floor - 1.0, 0.0, 1.0);
}
flat out vec4 v_seg;
void main() {
    int band = int(floor(a_attr.x + 0.5));
    float alpha = a_attr.y;
    if (u_pulse == 1) {
        float s = fract(u_t - a_attr.y);
        alpha = s < u_len ? 1.0 - s / u_len : 0.0;          // bright head, fading tail
    }
    alpha *= lineWeight(a_line.x, a_line.y);
    vec4 c = u_pal[clamp(band, 0, 7)];
    float ca = c.a * alpha;
    vec2 a = (a_seg.xy - u_off) * u_scale, b = (a_seg.zw - u_off) * u_scale;
    v_seg = vec4(a, b);
    if (band < 0 || !(ca > 0.0)) {                          // not drawn: outside the picture
        v_color = vec4(0.0);
        gl_Position = vec4(3.0, 3.0, 0.0, 1.0);
        return;
    }
    vec2 d = b - a;
    float L = length(d);
    vec2 t = L > 1e-6 ? d / L : vec2(1.0, 0.0);
    vec2 n = vec2(-t.y, t.x);
    float e = u_radius + 1.0;
    vec2 p = (a_corner.x < 0.5 ? a - t * e : b + t * e) + n * (a_corner.y * e);
    gl_Position = vec4(p / u_size * 2.0 - 1.0, 0.0, 1.0);
    v_color = vec4(c.rgb, ca);
}
