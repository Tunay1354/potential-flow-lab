#version 330 core
// Dynamic resolution (V2-06): the streamlines drawn into a smaller picture while the frame is expensive, stretched
// over the data area (bilinear). The picture holds premultiplied colour; it is blended over the grid.
out vec4 frag;
uniform sampler2D u_tex;
uniform vec2 u_origin;     // the data area's bottom-left corner in device pixels
uniform vec2 u_size;       // the data area in device pixels
uniform vec2 u_part;       // the share of the picture the lines were drawn into (its lower-left corner)
void main() {
    frag = texture(u_tex, (gl_FragCoord.xy - u_origin) / u_size * u_part);
}
