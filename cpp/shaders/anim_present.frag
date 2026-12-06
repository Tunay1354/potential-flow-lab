#version 330 core
// The animation picture (V2-17) over the plot's data area: one texel per device pixel, premultiplied.
out vec4 frag;
uniform sampler2D u_tex;
uniform vec2 u_origin;                       // the data area's bottom-left corner in device pixels
uniform vec2 u_size;                         // the data area (and the picture) in device pixels
uniform int u_useMask;                       // Pulses (V2-17a): shown only where a streamline is drawn now
uniform sampler2D u_mask;                    // the lines drawn now, wide (its alpha), in its lower-left u_maskPart
uniform vec2 u_maskPart;
void main() {
    vec2 uv = (gl_FragCoord.xy - u_origin) / u_size;
    frag = texture(u_tex, uv);
    if (u_useMask == 1)
        frag *= texture(u_mask, uv * u_maskPart).a;
}
