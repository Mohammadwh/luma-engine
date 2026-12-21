// Run in an isolated WebGL2 web view after loading SceneShaders.js.
function runShaderTests() {
    const c = document.createElement("canvas");
    c.width = c.height = 4;
    const gl = c.getContext("webgl2", {antialias:false, premultipliedAlpha:false});
    if (!gl) throw Error("WebGL2 unavailable");
    function attribute(index, size, data) {
        gl.bindBuffer(gl.ARRAY_BUFFER, gl.createBuffer());
        gl.bufferData(gl.ARRAY_BUFFER, new Float32Array(data), gl.STATIC_DRAW);
        gl.vertexAttribPointer(index,size,gl.FLOAT,false,0,0);
        gl.enableVertexAttribArray(index);
    }
    attribute(0,3,[-1,-1,0, 3,-1,0, -1,3,0]);
    attribute(1,3,[0,0,1, 0,0,1, 0,0,1]);
    attribute(2,2,[0,0, 2,0, 0,2]);
    const texture = gl.createTexture();
    gl.bindTexture(gl.TEXTURE_2D, texture);
    gl.texImage2D(gl.TEXTURE_2D,0,gl.RGBA,1,1,0,gl.RGBA,gl.UNSIGNED_BYTE,new Uint8Array([128,64,255,255]));
    const frame = {resolution:[4,4], time:1, textures:[texture], color:[1,1,1,1],
        light:{direction:[0,0,1], color:[.5,.5,.5], ambient:.25}, audio:new Float32Array(128)};
    function render(spec, expected, timed = false, reactive = false) {
        const s = SceneShaders.compile(gl,spec);
        if (s.usesTime !== timed || s.usesAudio !== reactive)
            throw Error("Incorrect shader update flags");
        s.bind(frame);
        gl.drawArrays(gl.TRIANGLES,0,3);
        const result = new Uint8Array(4);
        gl.readPixels(0,0,1,1,gl.RGBA,gl.UNSIGNED_BYTE,result);
        s.dispose();
        const error = gl.getError();
        if (error || expected.some((v,i)=>Math.abs(v - result[i])>1))
            throw Error("Expected " + expected + " got " + result + " with GL error " + error);
    }
    render({}, [128,64,255,255]);
    render({mesh:true}, [96,48,191,255]);
    frame.color[3] = 0;
    render({mesh:true}, [96,48,191,255]); // Invisible mesh leaves the previous pixel untouched.
    frame.color[3] = 1;
    render({fragment:`
        void mainImage(out vec4 color, in vec2 p) {
            color=vec4(p/iResolution.xy,iTime,1.);
        }`}, [32,32,255,255], true);
    frame.uniforms = {tint:"0.5 0.5 1"};
    frame.audio[0] = 1;
    frame.audio[64] = .5;
    render({vertex:`
        #include "common_vertex.h"
        attribute vec3 a_Position;
        uniform mat4 g_ModelViewProjectionMatrix;
        void main() { gl_Position = mul(vec4(a_Position,1.),g_ModelViewProjectionMatrix); }`,
        fragment:`
        #include "common.h"
        #include "common_fragment.h"
        #include "common_blending.h"
        // [COMBO] {"combo":"REACTIVE","default":1}
        uniform float g_AudioSpectrum16Left[16];
        uniform float g_AudioSpectrum32Right[32];
        uniform vec3 g_Tint; // {"material":"tint","default":"1 1 1"}
        uniform float g_Scale; // {"default":0.5}
        uniform sampler2D g_Texture0;
        void main() {
            #if REACTIVE
            vec3 c = vec3(g_AudioSpectrum16Left[0],g_AudioSpectrum32Right[0],g_Scale);
            gl_FragColor=vec4(saturate(c * g_Tint),texSample2D(g_Texture0,CAST2(0.)).a);
            #endif
        }`}, [32,32,128,255], false, true);
    frame.audio.fill(0);
    render({fragment:`#version 300 es
        uniform vec2 g_PointerPosition;
        uniform float g_AudioSpectrum64Right[64];
        out vec4 pixel;
        void main(){ pixel = vec4(g_PointerPosition,g_AudioSpectrum64Right[0],1.); }`
    }, [128,128,0,255], false, true);
    frame.model = [0,2,0,0, -1,0,0,0, 0,0,.5,0, 4,5,6,1];
    frame.textureSizes = [[1,1],[2,4]];
    render({combos:{FLIP:1}, fragment:`
        // [COMBO] {"combo":"FLIP","default":0}
        uniform mat4 g_ModelMatrix, g_ModelMatrixInverse;
        uniform vec4 g_Texture1Texel;
        uniform float g_Time;
        void main(){
            /* GLSL declarations in comments must not change shader output. */
            vec4 p = g_ModelMatrixInverse * g_ModelMatrix * vec4(g_Texture1Texel.xy,g_Time,1.);
            #if FLIP
            p.xy = p.yx;
            #endif
            gl_FragColor = p;
        }`}, [64,128,255,255], true);
    for (const [spec, msg] of [[{fragment:"bad code"},"Fragment shader"],
                               [{vertex:"bad code"},"Vertex shader"],
                               [{fragment:"uniform Params {vec4 tint;}; void main(){gl_FragColor=tint;}"},"Uniform blocks"],
                               [{fragment:'#include "../other"'},"Unsupported shader header"],
                               [{fragment:"/*x".repeat(80000)},"Unterminated shader comment"],
                               [{fragment:"x".repeat(524289)},"oversized"]]) {
        try { SceneShaders.compile(gl,spec); }
        catch (e) { if (e.message.includes(msg)) continue; throw e; }
        throw Error("Invalid shader was accepted");
    }
    return "Shader tests passed";
}
