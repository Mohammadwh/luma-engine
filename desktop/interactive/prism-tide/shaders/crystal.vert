#version 300 es
precision highp float;
in vec3 a_Position;
in vec2 a_TexCoord;
uniform mat4 g_ModelMatrix;
uniform mat4 g_ViewMatrix;
uniform mat4 g_ProjectionMatrix;
uniform float g_Time;
out vec3 worldPosition;
out vec3 barycentric;

void main() {
    vec4 p = g_ModelMatrix*vec4(a_Position,1.0);
    p.y += 0.04*sin(g_Time*0.82);
    worldPosition = p.xyz;
    barycentric = vec3(a_TexCoord, 1.0-a_TexCoord.x-a_TexCoord.y);
    gl_Position = g_ProjectionMatrix*g_ViewMatrix*p;
}
