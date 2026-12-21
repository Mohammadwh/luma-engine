#version 300 es
precision highp float;
uniform vec3 g_Screen;
uniform vec2 g_PointerPosition;
uniform float g_Time;
uniform float g_AudioSpectrum16Left[16];
uniform float g_AudioSpectrum16Right[16];
out vec4 fragColor;

float hash(vec2 p) {
    vec3 f = fract(p.xyx * vec3(0.1031, 0.1030, 0.0973));
    f += dot(f, f.yzx + 33.33);
    return fract((f.x + f.y) * f.z);
}

float noise(vec2 p) {
    vec2 a = floor(p), b = fract(p);
    b = b*b*(3.0 - 2.0*b);
    return mix(mix(hash(a),hash(a + vec2(1,0)),b.x),
               mix(hash(a + vec2(0,1)),hash(a + vec2(1,1)),b.x), b.y);
}

float ridge(float x, float seed) {
    float n = 0.0;
    for (int i=0; i<6; ++i) {
        n += (noise(vec2(x, seed)) - 0.5) * exp2(-float(i)*0.93);
        x = x*2.09 + 1.0;
    }
    return n;
}

vec3 stars(vec2 p, float density, float glow) {
    vec2 grid = p*density;
    vec2 cell = floor(grid);
    float seed = hash(cell);
    vec2 d = fract(grid) - 0.2 - 0.6*vec2(hash(cell + 0.1), hash(cell + 0.2));
    float r = length(d);
    float sparkle = 0.8 + 0.2*sin(g_Time + seed * 214.0);
    float star = 0.7*exp(-r*80.0) + 0.09*exp(-r*13.0);
    star += (exp(-abs(d.x)*130.0-abs(d.y)*13.0)
           + exp(-abs(d.y)*130.0-abs(d.x)*13.0)) * glow;
    return mix(vec3(0.27,0.75,1.0),vec3(1.0,0.7,0.9),hash(cell+0.3)) *
           star * sparkle * smoothstep(0.81,1.0,seed);
}

void main() {
    vec2 p = (gl_FragCoord.xy - 0.5*g_Screen.xy) / g_Screen.y;
    float t = g_Time;
    float bass = 0.5*(g_AudioSpectrum16Left[0] + g_AudioSpectrum16Right[0]);
    float air = 0.5*(g_AudioSpectrum16Left[5] + g_AudioSpectrum16Right[5]);
    vec2 look = (g_PointerPosition-0.5)*vec2(1.0,-1.0);
    vec2 q = p - vec2(0.0,0.046) + look*0.026;
    float r = length(q);
    float level = p.y + 0.241;
    vec3 ice = vec3(0.1,0.84,1.0);
    vec3 lilac = vec3(0.62,0.28,1.0);
    vec3 tone = mix(ice, lilac, smoothstep(-0.41, 0.35, p.x));
    vec3 color = vec3(0.012,0.024,0.078);

    if (level > 0.0) {
        vec2 cloud = vec2(p.x, p.y - 0.23*p.x + 0.05*sin(7.0*p.x + t*0.07));
        float veil = 0.55*noise(cloud*5.0 + t*0.014) + 0.30*noise(cloud*12.0) + 0.15*noise(cloud*26.0);
        color += tone * (0.11 + 0.4*veil*veil) * exp(-abs(cloud.y)*5.0);
        color += (1.1 + 0.4*bass) * tone * exp(-r*5.8);
        color += vec3(0.3,0.35,0.7) * exp(-level*8.0);
        color += (stars(p + look*0.01,48.0,0.0) + 1.7*stars(p + look*0.017,15.0,0.09))*(1.0+air);

        // A spectral halo, with a thin outer edge and slowly moving glints.
        float theta = atan(q.y,q.x);
        float dist = abs(r - 0.30 - 0.004*sin(t*0.5) - 0.008*bass);
        float arc = pow(0.5 + 0.5*cos(theta*2.0 + t*0.16),2.0);
        float stroke = exp(-dist*840.0) + 0.1*exp(-dist*95.0);
        color += tone * (0.14 + 0.95*arc) * stroke;
        color += 0.16*tone*exp(-abs(dist-0.016)*750.0);
        float phase = t*0.22 + 0.47;
        vec2 orbit = vec2(cos(phase),sin(phase))*(0.3 + 0.004*sin(t*0.5) + 0.008*bass);
        vec2 d = abs(q - orbit);
        float flare = exp(-length(d)*61.0) + exp(-194.0*d.x - 21.0*d.y)
                                             + exp(-194.0*d.y - 21.0*d.x);
        color += mix(tone,vec3(1.0),0.4)*flare*(1.0 + air);
        color += tone*exp(-length(q+orbit)*162.0)*1.7;

        for (int i=0; i<3; i++) {
            float z = float(i);
            float u = p.x + z*look.x*0.01;
            if (level > (0.25 + 0.21*abs(u))*exp(-z*0.63)) break;
            float peak = ridge(u*(5.7+z), 4.3+z*2.8);
            float mountain = (0.09 + 0.21*abs(u) + peak*0.16)*exp(-z*0.63);
            mountain *= 0.31 + 0.69*smoothstep(0.015,0.34,abs(u));
            vec3 rock = mix(vec3(0.035,0.05,0.17),tone*0.65,exp(-level*8.0))*exp(-z*0.9);
            color = mix(color,rock,1.0-smoothstep(mountain-0.001, mountain+0.001, level));
        }
    } else {
        // Perspective-compressed wavelets reflect the crystal below the horizon.
        float depth = -level;
        float z = 1.0/(0.15 + 3.5*depth);
        vec2 lake = vec2(10.0*p.x*z, 8.0*z + t*0.7);
        float wave = noise(lake) + 0.46*noise(lake*2.4 - t*0.5) + 0.23*noise(lake*5.1);
        float streak = smoothstep(0.61,1.46,wave);
        float x = abs(p.x + (noise(lake*0.55)-0.5)*depth*0.6);
        color += tone*(0.17 + 0.11*wave) * exp(-depth*16.0);
        color += tone*(0.12 + 0.38*streak)*exp(-x*6.0);
        color += (ice + vec3(0.6,0.0,0.0))*exp(-x*29.0)*(0.14 + 1.45*streak*streak)*(1.0 + bass);
    }
    color *= 1.0 - 0.64*smoothstep(0.14,1.05,r);
    color += (hash(gl_FragCoord.xy)-0.5)*0.009;
    fragColor = vec4(color, 1.0);
}
