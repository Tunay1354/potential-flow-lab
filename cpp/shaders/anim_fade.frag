#version 330 core
// Particles' trails (V2-17): last frame's picture, faded, at its place in this frame's view (a pan moves it by whole
// pixels; a zoom stretches it). The C++ twin: plot/anim_raster.cpp animCarry + animFade.
out vec4 frag;
uniform sampler2D u_src;                     // last frame's picture (border: transparent)
uniform vec2 u_srcSize;                      // its pixels
uniform vec2 u_ratio;                        // this pixel's centre → the old picture's pixels: centre · ratio + off
uniform vec2 u_off;
uniform float u_keep;
uniform float u_eps;
void main() {
    vec2 q = gl_FragCoord.xy * u_ratio + u_off;
    frag = max(texture(u_src, q / u_srcSize) * u_keep - u_eps, 0.0);
}
