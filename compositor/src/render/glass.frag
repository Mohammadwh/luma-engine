#version 100
//_DEFINES_
#ifdef EXTERNAL
#extension GL_OES_EGL_image_external : require
#endif

precision mediump float;
#ifdef EXTERNAL
uniform samplerExternalOES tex;
#else
uniform sampler2D tex;
#endif
varying vec2 v_coords;
uniform float alpha;
uniform vec4 liquid; // accent and strength
uniform sampler2D behind;
#ifdef DEBUG_FLAGS
uniform float tint;
#endif
#ifdef GL_FRAGMENT_PRECISION_HIGH
precision highp float;
#endif
uniform vec3 uvX;
uniform vec3 uvY;
uniform vec4 crop;
uniform vec4 optics; // frost, rim, native, layer
uniform vec4 region; // whole pane in output UV including off-screen parts
uniform vec4 pane;   // logical width, height, corner radius and output scale

// Rotated, concentric pairs give a normalized, symmetric low-pass kernel.
// Clamp taps at output boundaries even on drivers with wrapping textures.
vec3 paper(vec2 p) {
    return texture2D(behind, clamp((p - crop.xy) / crop.zw, vec2(0.0), vec2(1.0))).rgb;
}
vec3 pairAt(vec2 uv, vec2 delta) {
    return paper(uv + delta) + paper(uv - delta);
}
vec3 frost(vec2 uv, vec2 stepUV) {
    vec3 nearRing = pairAt(uv, stepUV * vec2(0.31, 0.14))
                  + pairAt(uv, stepUV * vec2(-0.14, 0.31));
    vec3 midRing  = pairAt(uv, stepUV * vec2(0.20, 0.64))
                  + pairAt(uv, stepUV * vec2(-0.64, 0.20));
    vec3 farRing  = pairAt(uv, stepUV * vec2(-0.65, 0.76))
                  + pairAt(uv, stepUV * vec2(0.76, 0.65));
    return paper(uv) * 0.148 + nearRing * 0.118 + midRing * 0.062 + farRing * 0.033;
}

// Sample the visible stack below this window. Compute
// distance in logical pixels so narrow and wide panes have the same bevel.
vec4 lens(vec2 uv) {
    vec2 span = max(pane.xy, vec2(1.0));
    vec2 local = (uv - region.xy) / region.zw - 0.5;
    vec2 point = span * local;
    vec2 q = abs(point) - 0.5 * span + pane.z;
    vec2 curve = max(q, vec2(0.0));
    float arc = length(curve);
    float depth = pane.z - (arc + min(max(q.x, q.y), 0.0));
    vec2 axis = q.x > q.y ? vec2(1.0, 0.0) : vec2(0.0, 1.0);
    vec2 normal = sign(point) * (arc > 0.0001 ? curve / max(arc, 0.0001) : axis);

    float s = liquid.w;
    float bevel = min(min(span.x, span.y) * 0.24, 16.0 + s * 15.0);
    float slope = 1.0 - clamp(depth / bevel, 0.0, 1.0);
    float bend = slope * slope;
    vec2 pixelUV = region.zw / span;
    // A weak central magnification and an increasingly steep edge. Pull
    // samples in along the local normal, including around curved corners.
    vec2 offset = local * region.zw * (0.012 + s * 0.032);
    offset += pixelUV * normal * (bevel * bend * (0.46 + 0.57 * s));
    // A layer may hold several rounded islands separated by clear pixels.
    // Follow the local alpha boundary instead of bending the whole output.
    if (optics.w > 0.5) {
        vec2 tap = 14.0 / span;
        vec2 edge = vec2(texture2D(tex, v_coords - vec2(tap.x, 0.0)).a
                        -texture2D(tex, v_coords + vec2(tap.x, 0.0)).a,
                         texture2D(tex, v_coords - vec2(0.0, tap.y)).a
                        -texture2D(tex, v_coords + vec2(0.0, tap.y)).a);
        offset = pixelUV * edge * (4.0 + 7.5 * s);
    }
    vec3 rgb = frost(uv - offset, pixelUV * (1.8 + 27.0 * optics.x) * (1.0 - 0.66 * bend));

    float luma = dot(rgb, vec3(0.2126, 0.7152, 0.0722));
    // Keep dark desktops luminous while limiting glare behind white glyphs.
    rgb = max(mix(vec3(luma), rgb, 1.1 + 0.26 * s), vec3(0.0));
    rgb *= 1.02 - 0.43 * smoothstep(0.16, 0.90, luma);
    // Roll off vivid highlights so light type remains legible.
    rgb /= 1.0 + 0.34 * max(0.0, max(max(rgb.r,rgb.g),rgb.b)-0.44);
    float wash = clamp(0.45 - local.y - 0.4 * local.x, 0.0, 1.0);
    rgb = mix(rgb, liquid.rgb, 0.048 + 0.084 * s) + 0.022 + 0.052 * wash;

    // Key and reflected light run around the rim. The wider dark band
    // just inside the highlight makes the glass read as a curved surface.
    float incidence = dot(normal, vec2(-0.6, -0.8));
    float glint = max(incidence, -0.64 * incidence);
    float rim = 1.0 - smoothstep(0.6, 1.8, depth * pane.w);
    float shoulder = 1.0 - smoothstep(0.0, 5.0, max(0.0, depth));
    rgb *= 1.0 - optics.y * 0.24 * (bend - shoulder);
    rgb += optics.y * (0.065 + 0.12 * glint) * bend;
    rgb = mix(rgb, vec3(1.0), optics.y * ((0.22 + 0.75 * glint) * rim + 0.12 * shoulder));
    float coverage = smoothstep(-0.5, 0.5, depth * pane.w);
    return vec4(clamp(rgb, 0.0, 1.0), coverage);
}

void main() {
    vec4 c=texture2D(tex,v_coords);
#ifdef NO_ALPHA
    c.a=1.0;
#endif
    if (c.a > 0.003) {
        vec3 pos = vec3(gl_FragCoord.xy,1.0);
        vec2 uv = vec2(dot(pos,uvX),dot(pos,uvY));
        vec3 ink=c.rgb/max(0.001,c.a);
        float peak = max(ink.r,max(ink.g,ink.b));
        float chroma = peak - min(ink.r,min(ink.g,ink.b));
        float preserve = max(smoothstep(0.37,0.82,peak),smoothstep(0.16,0.52,chroma));
        vec4 base=lens(uv);
        // Transparent shell layers are masks. Leave the invisible area outside
        // the menu, dock islands and round corners entirely untouched.
        float native=optics.z;
        float weight=mix(0.08+liquid.w*0.29,0.15+liquid.w*0.40,native);
        float coverage=mix(base.a,1.0,optics.w);
        float blend=coverage*(1.0-preserve)*weight;
        // Fill out the native translucent wash with blurred pixels, without
        // letting crisp text from an underlying window bleed through.
        float fill=native*coverage*smoothstep(0.04,0.50,c.a);
        vec3 inked=mix(ink,base.rgb,blend);
        float opacity=mix(c.a,1.0,fill);
        c=vec4(inked*opacity,opacity);
    }
    c*=alpha;
#ifdef DEBUG_FLAGS
    if(tint == 1.0) c = c * 0.8 + vec4(0.0,0.2,0.0,0.2);
#endif
    gl_FragColor=c;
}
