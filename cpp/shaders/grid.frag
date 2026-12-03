#version 330 core
// The data grid per pixel (V2-04): two levels × two axes of 1-pixel lines, antialiased like Qt's (a line covers a
// pixel by how much of it lies inside), faded like pyqtgraph's GridItem (alpha from cpp/src/plot/grid.cpp).
// Everything is in pixels relative to the data area: no big coordinate ever reaches the GPU.
out vec4 frag;
uniform vec2 u_origin;     // the data area's bottom-left corner in device pixels (window coordinates)
uniform vec2 u_size;       // the data area in logical pixels
uniform float u_dpr;       // device pixels per logical pixel
uniform vec3 u_color;
uniform vec2 u_first[2];   // [level]: a line's position (x, y), logical px from the top left
uniform vec2 u_step[2];    // [level]: pixels between lines
uniform vec2 u_alpha[2];   // [level]: line opacity
float cover(float pos, float first, float step) {
    if (step <= 0.0) return 0.0;
    float d = mod(pos - first + 0.5 * step, step) - 0.5 * step;
    return clamp(1.0 - abs(d) * u_dpr, 0.0, 1.0);
}
void main() {
    vec2 dev = gl_FragCoord.xy - u_origin;
    vec2 p = vec2(dev.x / u_dpr, u_size.y - dev.y / u_dpr);
    float keep = 1.0;
    for (int i = 0; i < 2; ++i) {
        keep *= 1.0 - u_alpha[i].x * cover(p.x, u_first[i].x, u_step[i].x);
        keep *= 1.0 - u_alpha[i].y * cover(p.y, u_first[i].y, u_step[i].y);
    }
    float a = 1.0 - keep;
    frag = vec4(u_color * a, a);
}
