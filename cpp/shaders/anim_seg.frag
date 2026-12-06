#version 330 core
// Animation pieces (V2-17): the round, smoothed edge per pixel (1.x kernel.draw_segments); premultiplied out.
in vec4 v_color;
flat in vec4 v_seg;
uniform float u_radius;
out vec4 frag;
void main() {
    vec2 p = gl_FragCoord.xy;                               // pixel centre (i + 0.5, j + 0.5)
    vec2 a = v_seg.xy, d = v_seg.zw - v_seg.xy;
    float L2 = d.x * d.x + d.y * d.y;
    float t = L2 > 0.0 ? clamp(((p.x - a.x) * d.x + (p.y - a.y) * d.y) / L2, 0.0, 1.0) : 0.0;
    float qx = a.x + t * d.x - p.x, qy = a.y + t * d.y - p.y;
    float cov = u_radius + 0.5 - sqrt(qx * qx + qy * qy);
    if (cov <= 0.0)
        discard;
    float al = v_color.a * min(cov, 1.0);
    frag = vec4(v_color.rgb * al, al);
}
