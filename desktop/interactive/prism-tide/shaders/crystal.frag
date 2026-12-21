#version 300 es
precision highp float;
in vec3 worldPosition;
in vec3 barycentric;
uniform vec3 g_EyePosition;
uniform float g_Time;
uniform float g_AudioSpectrum16Left[16];
uniform float g_AudioSpectrum16Right[16];
out vec4 fragColor;

void main() {
    vec3 n = normalize(cross(dFdx(worldPosition), dFdy(worldPosition)));
    vec3 ray = normalize(worldPosition-g_EyePosition);
    vec3 r = reflect(ray,n);
    vec3 t = refract(ray,n,0.68);
    float fresnel = pow(1.0 - clamp(-dot(ray,n),0.0,1.0), 3.0);
    float pulse = 0.5*(g_AudioSpectrum16Left[1]+g_AudioSpectrum16Right[1]);
    vec3 ice = vec3(0.05,0.91,1.0);
    vec3 violet = vec3(0.6,0.2,1.0);
    vec3 c = vec3(0.012,0.032,0.13);
    c += mix(ice,violet,0.5+0.5*r.x)*(0.1+0.65*r.y*r.y);
    c += violet*max(-r.z,0.0)*0.2;
    c += mix(ice,violet,0.5+0.5*n.x)*fresnel;
    vec3 b = worldPosition-vec3(0.0,0.2,0.0);
    for (int i=1; i<=4; ++i) {
        float j = float(i);
        vec3 d = b + t*(0.83 + 0.19*j);
        float a = d.y + d.z*0.27 + d.x*cos(j*2.0+0.17*g_Time) + 0.5*sin(j*3.2+g_Time*0.11);
        c += mix(ice,violet,j*0.25) * exp(-abs(a)*19.0)*(0.36+0.65*pulse);
    }
    vec3 edge = barycentric/max(fwidth(barycentric),vec3(0.00001));
    float dist = min(edge.x,min(edge.y,edge.z));
    c += vec3(0.55,0.76,1.0)*(exp(-dist*2.1) + 0.16*exp(-dist*0.17));
    c += vec3(1.0,0.78,0.99)*pow(max(0.0,dot(r,normalize(vec3(1,0.7,-0.6)))),25.0);
    fragColor = vec4(c / (1.0 + 0.4*max(c-0.5,0.0)),1.0);
}
