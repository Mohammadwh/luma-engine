// This file runs inside Luma's bundled WebGL2 renderer. Project text goes to
// shaderSource only. Uniform values and metadata are data, never JavaScript.
globalThis.SceneShaders = (() => {
    "use strict";

    const vertex = `
        in vec3 a_Position, a_Normal;
        in vec2 a_TexCoord;
        uniform mat4 g_ModelViewProjectionMatrix;
        uniform mat3 g_NormalModelMatrix;
        out vec2 v_TexCoord, vUv, v_uv;
        out vec3 v_Normal;
        void main() {
            gl_Position = g_ModelViewProjectionMatrix * vec4(a_Position, 1.0);
            v_TexCoord = vUv = v_uv = a_TexCoord;
            v_Normal = g_NormalModelMatrix * a_Normal;
        }`;
    const fragment = `
        uniform sampler2D g_Texture0;
        uniform vec4 g_Color4;
        in vec2 v_TexCoord;
        out vec4 pixel;
        #ifdef LUMA_LIT
        in vec3 v_Normal;
        uniform vec3 g_LightDirection, g_LightColor;
        uniform float g_Ambient;
        #endif
        void main() {
            pixel = texture(g_Texture0, v_TexCoord) * g_Color4;
            #ifdef LUMA_LIT
            if (pixel.a < 1.0/255.0) discard;
            vec3 n = normalize(v_Normal) * (gl_FrontFacing ? 1.0 : -1.0);
            float diffuse = max(0.0, dot(n, normalize(g_LightDirection)));
            pixel.rgb *= g_Ambient + g_LightColor * diffuse;
            #endif
        }`;

    // Wallpaper Engine's common headers are normally provided by its editor.
    // Re-create basic operations here without consulting the host filesystem.
    const headers = {
        "common.h": `
            const float M_PI = 3.14159265, M_PI_HALF = 1.57079633, M_PI_2 = 6.28318531;
            const float SQRT_2 = 1.41421356, SQRT_3 = 1.73205081;
            float greyscale(vec3 c) { return dot(c, vec3(.299,.587,.114)); }
            vec2 rotateVec2(vec2 v, float a) {
                return mat2(cos(a), sin(a), -sin(a), cos(a)) * v;
            }
            vec3 hsv2rgb(vec3 c) {
                vec3 p = abs(mod(c.x*6.0 + vec3(0,4,2),6.0) - 3.0);
                return c.z * mix(vec3(1), clamp(p-1.0,0.0,1.0), c.y);
            }
            vec3 rgb2hsv(vec3 c) {
                float hi = max(c.r,max(c.g,c.b)), d = hi - min(c.r,min(c.g,c.b));
                if (d == 0.0) return vec3(0,0,hi);
                float h = hi == c.r ? (c.g-c.b)/d :
                          hi == c.g ? (c.b-c.r)/d + 2.0 : (c.r-c.g)/d + 4.0;
                return vec3(fract(h/6.0),d/hi,hi);
            }`,
        "common_fragment.h": `
            vec3 DecompressNormal(vec4 p) {
                vec2 xy = p.ag*2.0-1.0;
                return vec3(xy, sqrt(max(0.0,1.0-dot(xy,xy))));
            }
            vec4 DecompressNormalWithMask(vec4 p) { return vec4(DecompressNormal(p), p.r); }
            float ConvertSampleR8(vec4 p) { return p.r; }
            vec4 ConvertTexture0Format(vec4 p) { return p; }`,
        "common_vertex.h": `
            mat3 BuildTangentSpace(vec3 n, vec4 t) {
                return mat3(t.xyz, cross(n,t.xyz)*t.w, n);
            }
            mat3 BuildTangentSpace(mat3 m, vec3 n, vec4 t) { return m * BuildTangentSpace(n,t); }`,
        "common_blending.h": `
            vec3 ApplyBlending(int mode, vec3 base, vec3 over, float opacity) {
                if (mode == 1) over = min(base + over, vec3(1));
                if (mode == 2) over *= base;
                return mix(base,over,opacity);
            }`
    };
    const aliases = {
        texSample2D:"texture", texSample2DLod:"textureLod", texture2D:"texture",
        texture2DLod:"textureLod", frac:"fract", lerp:"mix", atan2:"atan",
        ddx:"dFdx", ddy:"dFdy", CAST2:"vec2", CAST3:"vec3", CAST4:"vec4",
        CAST3X3:"mat3", CASTI:"int", CASTU:"uint", CASTF:"float", HINT_LOOP:"",
        "mul(a,b)":"((b)*(a))", "saturate(x)":"clamp((x),0.0,1.0)",
        "MapTexCoordToFrameBuffer(uv)":"(uv)",
        "DECLARE_SAMPLER2D_PARAMETER(name)":"sampler2D name", "MAKE_SAMPLER2D_ARGUMENT(name)":"name"
    };
    const toy = {
        iResolution:"vec3", iTime:"float", iTimeDelta:"float", iMouse:"vec4", iDate:"vec4",
        iFrame:"int", iFrameRate:"float", iChannelResolution:"vec3[4]", iChannelTime:"float[4]",
        iChannel0:"sampler2D", iChannel1:"sampler2D", iChannel2:"sampler2D", iChannel3:"sampler2D"
    };

    // Read optional trailing editor comments, including aliases for material
    // names that differ from their GLSL identifiers.
    function metadata(source, combos, properties) {
        for (const line of source.split("\n")) {
            const pos = line.indexOf("//");
            if (pos < 0 || line.length > 4096) continue;
            const comment = line.slice(pos+2).trim();
            if (!comment.includes("{")) continue;
            let item;
            try { item = JSON.parse(comment.slice(comment.indexOf("{"))); }
            catch { continue; }
            if (comment.startsWith("[COMBO]") && typeof item.combo === "string")
                combos[item.combo] = item.default;
            const uniform = line.slice(0,pos).match(/\buniform\s+(?:(?:highp|mediump|lowp)\s+)?\w+\s+(\w+)/);
            if (uniform) properties.set(uniform[1], item);
        }
    }

    // Consume each block once, including malformed input with many nested
    // openers. Keep the original line numbers for WebGL compile diagnostics.
    function stripComments(source) {
        const pieces = [];
        const token = /\/\/[^\n]*|\/\*/g;
        let pos = 0, match;
        while ((match = token.exec(source))) {
            pieces.push(source.slice(pos,match.index), " ");
            if (match[0] === "/*") {
                const end = source.indexOf("*/", token.lastIndex);
                if (end < 0) throw Error("Unterminated shader comment.");
                pieces.push(source.slice(token.lastIndex,end).replace(/[^\n]/g,""));
                token.lastIndex = end+2;
            }
            pos = token.lastIndex;
        }
        return pieces.join("") + source.slice(pos);
    }

    function translate(source, isVertex, defines) {
        let prefix = "#version 300 es\nprecision highp float;\nprecision highp int;\n#define GLSL 1\n" + defines;
        const includes = new Set();
        source = stripComments(source.replace(/\r\n?/g,"\n"))
            .replace(/^[ \t\uFEFF]*#\s*(?:version\b|extension\s+GL_OES_standard_derivatives\b).*$/gm,"")
            .replace(/^[ \t]*#\s*include\s*["<]([^">\n]+)[">].*$/gm, (_,key) => {
                if (!Object.hasOwn(headers,key)) throw Error("Unsupported shader header: " + key.slice(0,100));
                includes.add(key);
                return "";
            });
        for (const [macro,value] of Object.entries(aliases)) {
            const id = macro.split("(")[0];
            if (!source.includes(id) || new RegExp("\\b(?:define|float|vec[234]|mat[234])\\s+" + id + "\\b").test(source))
                continue;
            prefix += "#define " + macro + " " + value + "\n";
        }
        for (const header of includes) prefix += headers[header] + "\n";
        source = source.replace(/\battribute\b/g, "in").replace(/\bvarying\b/g, isVertex ? "out" : "in");
        if (!isVertex) {
            if (/\bvoid\s+mainImage\s*\(/.test(source) && !/\bvoid\s+main\s*\(/.test(source)) {
                const declared = new Set(source.match(/\buniform\b[^;]*/g)?.join(" ").match(/\w+/g));
                for (const [id,type] of Object.entries(toy)) {
                    if (source.includes(id) && !declared.has(id))
                        prefix += "uniform " + type + " " + id + ";\n";
                }
                source += "\nvoid main(){mainImage(gl_FragColor,gl_FragCoord.xy);}\n";
            }
            if (/\bgl_FragColor\b/.test(source)) {
                prefix += "out vec4 lumaFragment;\n";
                source = source.replace(/\bgl_FragColor\b/g,"lumaFragment");
            }
        }
        return prefix + "#line 1\n" + source;
    }

    function compile(gl, spec = {}) {
        const vs = spec.vertex || vertex;
        const fs = spec.fragment || (spec.mesh ? "#define LUMA_LIT\n" : "") + fragment;
        if (typeof vs !== "string" || typeof fs !== "string" || vs.length + fs.length > 512*1024)
            throw Error("Invalid or oversized shader pair.");
        const combos = Object.create(null), properties = new Map();
        metadata(vs, combos, properties);
        metadata(fs, combos, properties);
        Object.assign(combos, spec.combos);
        let defines = "";
        for (const [key, value] of Object.entries(combos)) {
            if (/^[a-zA-Z_]\w{0,95}$/.test(key) && !key.startsWith("GL_") &&
                typeof value !== "object" && Number.isSafeInteger(Number(value)))
                defines += "#define " + key + " " + Number(value) + "\n";
            if (defines.length > 16384) throw Error("Too many shader combinations.");
        }
        const program = gl.createProgram();
        if (!program) throw Error("Could not create WebGL program.");
        function attach(type, source, name) {
            const shader = gl.createShader(type);
            if (!shader) throw Error("Could not allocate " + name + " shader.");
            try {
                gl.shaderSource(shader, source);
                gl.compileShader(shader);
                if (!gl.getShaderParameter(shader,gl.COMPILE_STATUS))
                    throw Error(name + " shader: " + (gl.getShaderInfoLog(shader) || "compilation failed")
                        .slice(0,800).replace(/\0/g,""));
                gl.attachShader(program,shader);
            } finally { gl.deleteShader(shader); }
        }
        try {
            attach(gl.VERTEX_SHADER, translate(vs, true, defines), "Vertex");
            attach(gl.FRAGMENT_SHADER, translate(fs, false, defines), "Fragment");
            [["a_Position","a_PositionVec4","aPosition","position","a_position"],
             ["a_Normal","aNormal","normal","a_normal"],
             ["a_TexCoord","a_TexCoordVec3","a_TexCoordVec4","uv","aTexCoord","a_uv"]]
                .forEach((ids,i) => ids.forEach(id => gl.bindAttribLocation(program,i,id)));
            gl.linkProgram(program);
            if (!gl.getProgramParameter(program,gl.LINK_STATUS))
                throw Error("Shader link: " + (gl.getProgramInfoLog(program) || "failed").slice(0,800));
            const setters = [];
            let usesAudio = false, usesTime = false;
            if (gl.getProgramParameter(program,gl.ACTIVE_UNIFORM_BLOCKS))
                throw Error("Uniform blocks are unsupported. Use standalone uniforms.");
            const count = gl.getProgramParameter(program,gl.ACTIVE_UNIFORMS);
            for (let i=0; i<count; ++i) {
                const info = gl.getActiveUniform(program,i);
                const id = info.name.replace(/\[0\]$/,"");
                const location = gl.getUniformLocation(program,info.name);
                // Mesa can enumerate uniforms from dead varyings even when
                // the linker has removed their storage. They need no upload.
                if (location === null) continue;
                usesAudio ||= /^(g_AudioSpectrum|u_audio|uAudio)/.test(id);
                usesTime ||= /^(g_Time|g_Frametime|g_Daytime|u_time|uTime|iTime|iTimeDelta|iFrame|iFrameRate|iDate|iChannelTime|g_PointerPositionLast)$/.test(id);
                setters.push(binding(gl, location, info, id, properties.get(id)));
            }
            let previous, lastFrame;
            return {
                program, usesAudio, usesTime,
                bind(frame) {
                    gl.useProgram(program);
                    const mouse = frame.mouse || [.5,.5];
                    // A cached shader can be bound to many meshes in one frame.
                    if (!lastFrame || frame.frame === undefined || frame.frame !== lastFrame.frame) {
                        previous = lastFrame?.point || mouse;
                        lastFrame = {frame:frame.frame, point:[mouse[0],mouse[1]]};
                    }
                    for (const setter of setters) setter(frame, previous);
                },
                dispose() { gl.deleteProgram(program); }
            };
        } catch (error) {
            gl.deleteProgram(program);
            throw error;
        }
    }

    const identity = [1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1];
    function multiply(a,b) {
        const matrix = new Float32Array(16);
        for (let i=0; i<16; ++i)
            for (let k=0; k<4; ++k)
                matrix[i] += a[(i%4)+4*k] * b[(i-i%4)+k];
        return matrix;
    }

    // Only evaluated when the linked program actually requests an inverse.
    // A layer temporarily scaled to zero should not propagate NaNs.
    function inverse(m) {
        const a = Float64Array.from(m), result = Float64Array.from(identity);
        for (let i=0; i<4; ++i) {
            let pivot = i;
            for (let j=i+1; j<4; ++j)
                if (Math.abs(a[j*4+i]) > Math.abs(a[pivot*4+i])) pivot = j;
            const divisor = a[pivot*4+i];
            if (Math.abs(divisor) < 1e-12) return identity;
            for (const data of [a,result]) {
                for (let k=0; k<4; ++k) {
                    const r = pivot*4+k, t = i*4+k;
                    [data[t],data[r]] = [data[r],data[t]];
                    data[t] /= divisor;
                }
            }
            for (let j=0; j<4; ++j) {
                if (j === i) continue;
                const factor = a[j*4+i];
                for (let k=0; k<4; ++k) {
                    a[j*4+k] -= factor*a[i*4+k];
                    result[j*4+k] -= factor*result[i*4+k];
                }
            }
        }
        return result;
    }

    function builtin(id, frame, previous) {
        const {time=0, delta=0, color=[1,1,1,1], mouse=[.5,.5], light={},
               view=identity, model=identity, projection=identity, mvp=identity} = frame;
        const [w,h] = frame.resolution;
        switch (id) {
        case "g_Time": case "u_time": case "uTime": case "iTime": return time;
        case "g_Frametime": case "iTimeDelta": return delta;
        case "iFrameRate": return delta > 0 ? 1/delta : 0;
        case "iFrame": return frame.frame || 0;
        case "g_Daytime": case "iDate": {
            const d = new Date();
            const sec = d.getHours()*3600 + d.getMinutes()*60 + d.getSeconds() + d.getMilliseconds()*.001;
            return id === "iDate" ? [d.getFullYear(),d.getMonth()+1,d.getDate(),sec] : sec/86400;
        }
        case "g_Screen": return [w,h,w/h];
        case "g_TexelSize": return [1/w,1/h];
        case "g_TexelSizeHalf": return [.5/w,.5/h];
        case "u_resolution": case "uResolution": case "iResolution": return [w,h,1];
        case "g_ParallaxPosition": case "g_PointerPosition": case "u_mouse": case "uMouse": return mouse;
        case "g_PointerPositionLast": return previous;
        case "iMouse": {
            const sign = frame.down ? 1 : -1;
            return [mouse[0]*w, (1-mouse[1])*h, frame.click ? sign*frame.click[0]*w : 0,
                    frame.click ? sign*(1-frame.click[1])*h : 0];
        }
        case "iChannelResolution": {
            const sizes = [];
            for (let i=0; i<4; ++i) sizes.push(...(frame.textureSizes?.[i] || [1,1]),1);
            return sizes;
        }
        case "iChannelTime": return [time,time,time,time];
        case "g_Color": case "g_Color4": case "u_color": case "uColor": return color;
        case "g_Alpha": return color[3] ?? 1;
        case "g_LightColor": return light.color || [1,1,1];
        case "g_LightDirection": return light.direction || [.5,.8,1];
        case "g_Ambient": return light.ambient ?? .25;
        case "g_NormalModelMatrix": case "uNormalMatrix": return frame.normalMatrix || [1,0,0,0,1,0,0,0,1];
        case "g_ModelViewProjectionMatrix": case "g_EffectModelViewProjectionMatrix":
        case "u_mvp": case "uMVP": return mvp;
        case "g_ModelMatrix": case "g_EffectModelMatrix": case "g_LayerModelMatrix":
        case "u_model": case "uModel": return model;
        case "g_ModelMatrixInverse": return inverse(model);
        case "g_EffectModelViewProjectionMatrixInverse": case "g_ModelViewProjectionMatrixInverse":
            return inverse(mvp);
        case "g_ViewMatrix": case "u_view": case "uView": return view;
        case "g_ProjectionMatrix": case "u_projection": case "uProjection": return projection;
        case "g_ViewProjectionMatrix": return multiply(projection,view);
        case "g_ModelViewMatrix": return multiply(view,model);
        case "g_ViewForward": return [-view[2],-view[6],-view[10]];
        case "g_ViewRight": return [view[0],view[4],view[8]];
        case "g_ViewUp": return [view[1],view[5],view[9]];
        case "g_EyePosition":
            return frame.eye || [0,4,8].map(i => -view[i]*view[12]-view[i+1]*view[13]-view[i+2]*view[14]);
        }
    }

    // The audio input contains 64 bins per channel. Derive shorter spectra
    // from the declared size, even if the linker discarded trailing elements.
    function spectrum(audio, count, side, output) {
        const width = 64/count;
        output.fill(0);
        if (!audio) return;
        for (let i=0; i<Math.min(count,output.length); ++i) {
            let sum = 0;
            for (let j=i*width; j<(i+1)*width; ++j) {
                const l = audio[j] || 0, r = audio[j+64] || 0;
                sum += side === "Left" ? l : side === "Right" ? r : (l+r)*.5;
            }
            output[i] = sum / width;
        }
    }

    function binding(gl, location, info, id, meta) {
        const slot = id.match(/^(?:g_Texture|iChannel|u_texture|uTexture)(\d)$/);
        if (info.type === gl.SAMPLER_2D) {
            const index = Number(slot?.[1] || 0);
            if (info.size > 1) throw Error("Use separate sampler2D uniforms for " + id);
            return frame => {
                gl.activeTexture(gl.TEXTURE0 + index);
                gl.bindTexture(gl.TEXTURE_2D, frame.textures?.[index] || frame.textures?.[0] || null);
                gl.uniform1i(location,index);
            };
        }
        const texture = id.match(/^g_Texture(\d)(Resolution|Texel|MipMapInfo|Rotation|Translation)$/);
        const audio = id.match(/^g_AudioSpectrum(16|32|64)(Left|Right|Average)$/);
        const {type,size} = info;
        const matrix = [0,0,gl.FLOAT_MAT2,gl.FLOAT_MAT3,gl.FLOAT_MAT4].indexOf(type);
        // Only allow methods selected from supported GL types.
        const groups = [[gl.FLOAT,gl.FLOAT_VEC2,gl.FLOAT_VEC3,gl.FLOAT_VEC4],
                        [gl.INT,gl.INT_VEC2,gl.INT_VEC3,gl.INT_VEC4],
                        [gl.BOOL,gl.BOOL_VEC2,gl.BOOL_VEC3,gl.BOOL_VEC4],
                        [gl.UNSIGNED_INT,gl.UNSIGNED_INT_VEC2,gl.UNSIGNED_INT_VEC3,gl.UNSIGNED_INT_VEC4]];
        const group = groups.findIndex(g => g.includes(type));
        if (group < 0 && matrix < 0) throw Error("Unsupported uniform type: " + id);
        const slots = matrix > 0 ? matrix*matrix : groups[group].indexOf(type)+1;
        const method = matrix > 0 ? "uniformMatrix"+matrix+"fv" : "uniform"+slots+["fv","iv","iv","uiv"][group];
        const values = group === 3 ? new Uint32Array(slots*size) : group > 0 ?
            new Int32Array(slots*size) : new Float32Array(slots*size);

        return (frame, previous) => {
            let v = frame.uniforms;
            v = v && Object.hasOwn(v,id) ? v[id] :
                v && typeof meta?.material === "string" && Object.hasOwn(v,meta.material) ? v[meta.material] : undefined;
            if (v === undefined && (audio || /^(?:u_audio|uAudio)(?:Level)?$/.test(id))) {
                spectrum(frame.audio, audio ? Number(audio[1]) : size === 1 ? 1 :
                    size <= 16 ? 16 : size <= 32 ? 32 : 64, audio?.[2], values);
                v = values;
            }
            if (v === undefined && texture) {
                const [w,h] = frame.textureSizes?.[Number(texture[1])] || [1,1];
                switch (texture[2]) {
                case "Resolution": v = [w,h,w,h]; break;
                case "Texel": v = [1/w,1/h,w,h]; break;
                case "MipMapInfo": v = frame.mipLevels?.[Number(texture[1])] ?? 1; break;
                case "Rotation": v = [1,0,0,1]; break;
                case "Translation": v = [0,0]; break;
                }
            }
            if (v === undefined) v = builtin(id,frame,previous) ?? meta?.default ?? 0;
            if (v !== values) {
                if (v && Object.hasOwn(v,"value")) v = v.value;
                if (typeof v === "string") v = v.slice(0,4096).trim().split(/[\s,]+/);
                if (!Array.isArray(v) && !ArrayBuffer.isView(v)) v = [v];
                for (let i=0; i<values.length; ++i) {
                    const n = v[i];
                    values[i] = (typeof n === "number" || typeof n === "string" || typeof n === "boolean")
                        && Number.isFinite(Number(n)) ? Number(n) : 0;
                }
            }
            if (matrix > 0) gl[method](location,false,values);
            else gl[method](location,values);
        };
    }
    return Object.freeze({compile});
})();
