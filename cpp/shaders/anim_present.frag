#version 330 core
// The animation picture (V2-17) over the plot's data area: one texel per device pixel, premultiplied.
out vec4 frag;
uniform sampler2D u_tex;
uniform vec2 u_origin;                       // the data area's bottom-left corner in device pixels
uniform vec2 u_size;                         // the data area (and the picture) in device pixels
void main() {
    frag = texture(u_tex, (gl_FragCoord.xy - u_origin) / u_size);
}
