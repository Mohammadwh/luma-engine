// The only executable code in the scene page is bundled with Luma. The native
// loader supplies bounded JSON, decoded bitmaps and GLSL source, never URLs to
// project scripts. All matrices here use WebGL column-major order.
globalThis.lumaScene = (() => {
    "use strict";
    const identity = [1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1];
    const white = [1,1,1,1], origin = [0,0,0], rad = Math.PI / 180;
    const clamp = x => Math.max(0, Math.min(1, Number(x) || 0));
    const dot = (a,b) => a[0]*b[0] + a[1]*b[1] + a[2]*b[2];
    const cross = (a,b) => [a[1]*b[2]-a[2]*b[1], a[2]*b[0]-a[0]*b[2], a[0]*b[1]-a[1]*b[0]];
    const normalize = v => {
        const length = Math.hypot(...v) || 1;
        return v.map(x => x / length);
    };
    function mul(a,b) {
        const c = new Float32Array(16);
        for (let j=0; j<16; j+=4)
            for (let i=0; i<4; ++i)
                c[i+j] = a[i]*b[j] + a[i+4]*b[j+1] + a[i+8]*b[j+2] + a[i+12]*b[j+3];
        return c;
    }
    function lookAt(eye, center, up) {
        if (eye.every((x,i) => x === center[i])) eye[2] += 5;
        const z = normalize(eye.map((v,i) => v - center[i]));
        const side = cross(up,z);
        const x = normalize(Math.hypot(...side) > 1e-6 ? side :
                            cross(Math.abs(z[1]) > .9 ? [1,0,0] : [0,1,0],z));
        const y = cross(z,x);
        return [x[0],y[0],z[0],0, x[1],y[1],z[1],0, x[2],y[2],z[2],0,
                -dot(x,eye),-dot(y,eye),-dot(z,eye),1];
    }
    function perspective({fov=45,near=.1,far=1000}, aspect) {
        const f = 1/Math.tan(fov*rad/2);
        return [f/aspect,0,0,0, 0,f,0,0, 0,0,(far+near)/(near-far),-1, 0,0,2*far*near/(near-far),0];
    }
    function amplitude({band, strength=1}) {
        const [lo,hi] = band === "bass" ? [0,8] : band === "mid" ? [8,32] :
                        band === "treble" ? [32,64] : [0,64];
        let peak = 0;
        for (let i=lo; i<hi; ++i) peak = Math.max(peak,audio[i],audio[i+64]);
        return peak*strength;
    }
    function transform(layer, dx, dy) {
        const spin = layer.spin || origin;
        const angles = (layer.rotation || origin).map((v,i) => (v + spin[i]*time)*rad);
        const [x,y,z] = angles.map(Math.cos), [a,b,c] = angles.map(Math.sin);
        const model = [y*z,y*c,-b,0, a*b*z-x*c,a*b*c+x*z,a*y,0, x*b*z+a*c,x*b*c-a*z,x*y,0,
                       ...(layer.position || origin),1];
        model[12] += dx * (layer.parallax?.[0] || 0);
        model[13] += dy * (layer.parallax?.[1] || 0);
        const normalMatrix = new Float32Array(9);
        const pulse = layer.audio ? 1 + amplitude(layer.audio) : 1;
        for (let i=0; i<3; ++i) {
            const size = layer.type === "image" && i<2 ? layer.size[i]/2 : 1;
            const scale = (layer.scale?.[i] ?? 1) * size * pulse;
            for (let j=0; j<3; ++j) {
                // Inverse transpose of a rotation followed by axis scaling.
                normalMatrix[3*i+j] = scale ? model[4*i+j]/scale : 0;
                model[4*i+j] *= scale;
            }
        }
        return {model,normalMatrix};
    }

    let canvas, gl, scene, projection, ortho, quad, screen, maxSide;
    let pixelsLeft = 48 * 1024 * 1024;
    let initialized = false, closed = false, paused = false, moving = false, mode = 0;
    let scheduled = 0, previous, frame = 0, time = 0;
    let cursor = [.5,.5], click, down = false;
    const audio = new Float32Array(128);
    const layers = [], targets = [], cleanup = [];
    const programs = new Map(), textures = new Map();

    function stop() {
        if (closed) return;
        closed = true;
        cancelAnimationFrame(scheduled);
        removeEventListener("resize",resize);
        for (const release of cleanup.reverse()) release();
        cleanup.length = layers.length = targets.length = 0;
        programs.clear();
        textures.clear();
    }
    function fail(error) {
        if (closed) return;
        api.status = String(error.message || error).slice(0,800);
        stop();
    }
    function skip(error) {
        api.skipped++;
        api.warning ||= String(error.message || error).slice(0,800);
    }
    function resource(type) {
        const object = gl["create"+type]();
        if (!object) throw Error("Failed to allocate a GPU resource.");
        cleanup.push(() => gl["delete"+type](object));
        return object;
    }
    function decode(s, Type) {
        const bytes = atob(s), data = new Uint8Array(bytes.length);
        for (let i=0; i<bytes.length; ++i) data[i] = bytes.charCodeAt(i);
        return new Type(data.buffer);
    }
    function geometry(positions, normals, uv, indices) {
        const vao = resource("VertexArray");
        gl.bindVertexArray(vao);
        for (const [i,data] of [positions,normals,uv].entries()) {
            gl.bindBuffer(gl.ARRAY_BUFFER, resource("Buffer"));
            gl.bufferData(gl.ARRAY_BUFFER, data, gl.STATIC_DRAW);
            gl.enableVertexAttribArray(i);
            gl.vertexAttribPointer(i,i === 2 ? 2 : 3,gl.FLOAT,false,0,0);
        }
        gl.bindBuffer(gl.ELEMENT_ARRAY_BUFFER, resource("Buffer"));
        gl.bufferData(gl.ELEMENT_ARRAY_BUFFER, indices, gl.STATIC_DRAW);
        gl.bindVertexArray(null);
        return {vao,count:indices.length};
    }
    function rectangle(screenSpace) {
        // Decoded glTF/image UVs start at the upper left, GL render targets
        // start at the lower left. Post passes sample the latter directly.
        return geometry(new Float32Array([-1,-1,0, 1,-1,0, 1,1,0, -1,1,0]),
                        new Float32Array([0,0,1, 0,0,1, 0,0,1, 0,0,1]),
                        new Float32Array(screenSpace ? [0,0,1,0,1,1,0,1] : [0,1,1,1,1,0,0,0]),
                        new Uint32Array([0,1,2,0,2,3]));
    }
    function sampler() {
        const texture = resource("Texture");
        gl.bindTexture(gl.TEXTURE_2D,texture);
        for (const key of [gl.TEXTURE_WRAP_S,gl.TEXTURE_WRAP_T])
            gl.texParameteri(gl.TEXTURE_2D,key,gl.CLAMP_TO_EDGE);
        gl.texParameteri(gl.TEXTURE_2D,gl.TEXTURE_MIN_FILTER,gl.LINEAR);
        gl.texParameteri(gl.TEXTURE_2D,gl.TEXTURE_MAG_FILTER,gl.LINEAR);
        return texture;
    }
    async function bitmap(data) {
        if (textures.has(data)) return textures.get(data);
        let image;
        if (data) {
            if (!/^data:image\/(png|jpeg|webp);base64,/i.test(data))
                throw Error("Scene textures must be embedded images.");
            image = new Image();
            image.src = data;
            await image.decode();
            const pixels = image.width * image.height;
            if (closed || image.width > maxSide || image.height > maxSide || pixels > pixelsLeft)
                throw Error("Scene textures exceed the GPU size limit.");
            pixelsLeft -= pixels;
        }
        const texture = sampler();
        if (image) {
            gl.texImage2D(gl.TEXTURE_2D,0,gl.RGBA,gl.RGBA,gl.UNSIGNED_BYTE,image);
            gl.generateMipmap(gl.TEXTURE_2D);
            gl.texParameteri(gl.TEXTURE_2D,gl.TEXTURE_MIN_FILTER,gl.LINEAR_MIPMAP_LINEAR);
        } else {
            gl.texImage2D(gl.TEXTURE_2D,0,gl.RGBA,1,1,0,gl.RGBA,gl.UNSIGNED_BYTE,new Uint8Array([255,255,255,255]));
        }
        const result = {texture,size:image ? [image.width,image.height] : [1,1]};
        textures.set(data,result);
        return result;
    }
    async function material(pass, mesh, base) {
        const key = JSON.stringify([mesh,pass.vertex,pass.fragment,pass.combos]);
        if (!programs.has(key)) {
            const shader = SceneShaders.compile(gl,{...pass,mesh});
            cleanup.push(() => shader.dispose());
            programs.set(key,shader);
        }
        const shader = programs.get(key);
        const slots = pass.textures?.slice() || [];
        slots[0] ||= base || null;
        const inputs = [];
        for (const source of slots) inputs.push(await bitmap(source));
        moving ||= shader.usesTime;
        api.usesAudio ||= shader.usesAudio;
        return {shader,inputs,uniforms:pass.uniforms || {}};
    }
    async function prepare(layer) {
        const mesh = layer.type === "mesh";
        const parts = [], effects = [];
        for (const primitive of mesh ? layer.meshes : [{}]) {
            const base = primitive.texture || layer.texture;
            const pass = primitive.passes?.[0] || layer.passes?.[0] || {};
            let surface;
            try { surface = await material(pass,mesh,base); }
            catch (error) {
                if (closed) return;
                if (!mesh && !base && !pass.textures?.[0]) throw error;
                skip(error);
                surface = await material({},mesh,base || pass.textures?.[0]);
            }
            const shape = mesh ? geometry(decode(primitive.positions,Float32Array),
                decode(primitive.normals,Float32Array),decode(primitive.uv,Float32Array),
                decode(primitive.indices,Uint32Array)) : quad;
            const color = white.map((_,i) => (layer.color?.[i] ?? 1) * (primitive.color?.[i] ?? 1));
            color[3] *= layer.opacity ?? 1;
            parts.push({surface,shape,color});
        }
        if (!parts.length) throw Error("No drawable mesh primitives.");
        for (const effect of (layer.passes || []).slice(1)) {
            try { effects.push(await material(effect,false,null)); }
            catch (error) { skip(error); }
        }
        moving ||= Boolean(layer.spin?.some(x=>x));
        api.usesAudio ||= Boolean(layer.audio);
        // Only keep transforms and GPU handles. Encoded mesh buffers and
        // shader source can be collected once all layers have been prepared.
        const {meshes,passes,texture,...properties} = layer;
        layers.push({layer:properties,mesh,parts,effects});
    }

    // Alternate between at most two shared color/depth targets. Reallocate
    // storage only when the size changes, never once per material or frame.
    function target(index) {
        if (!targets[index]) {
            const texture = sampler(), fbo = resource("Framebuffer"), depth = resource("Renderbuffer");
            gl.bindFramebuffer(gl.FRAMEBUFFER,fbo);
            gl.bindRenderbuffer(gl.RENDERBUFFER,depth);
            gl.framebufferTexture2D(gl.FRAMEBUFFER,gl.COLOR_ATTACHMENT0,gl.TEXTURE_2D,texture,0);
            gl.framebufferRenderbuffer(gl.FRAMEBUFFER,gl.DEPTH_ATTACHMENT,gl.RENDERBUFFER,depth);
            targets[index] = {texture,fbo,depth,size:[]};
        }
        const t = targets[index];
        const {width,height} = canvas;
        gl.bindFramebuffer(gl.FRAMEBUFFER,t.fbo);
        if (t.size[0] !== width || t.size[1] !== height) {
            gl.bindTexture(gl.TEXTURE_2D,t.texture);
            gl.texImage2D(gl.TEXTURE_2D,0,gl.RGBA,width,height,0,gl.RGBA,gl.UNSIGNED_BYTE,null);
            gl.bindRenderbuffer(gl.RENDERBUFFER,t.depth);
            gl.renderbufferStorage(gl.RENDERBUFFER,gl.DEPTH_COMPONENT24,width,height);
            if (gl.checkFramebufferStatus(gl.FRAMEBUFFER) !== gl.FRAMEBUFFER_COMPLETE)
                throw Error("The GPU cannot allocate a scene effect buffer.");
            t.size = [width,height];
        }
        gl.clearColor(0,0,0,0);
        gl.clear(gl.COLOR_BUFFER_BIT | gl.DEPTH_BUFFER_BIT);
        gl.disable(gl.BLEND);
        return t;
    }
    function composite(blend) {
        gl.bindFramebuffer(gl.FRAMEBUFFER,null);
        gl.enable(gl.BLEND);
        const src = blend === "multiply" ? gl.DST_COLOR : blend === "screen" ? gl.ONE : gl.SRC_ALPHA;
        const dst = blend === "additive" ? gl.ONE : blend === "screen" ? gl.ONE_MINUS_SRC_COLOR : gl.ONE_MINUS_SRC_ALPHA;
        gl.blendFuncSeparate(src,dst,gl.ONE,gl.ONE_MINUS_SRC_ALPHA);
    }
    function draw(shape,surface,state,previousTarget) {
        const {shader,inputs,uniforms} = surface;
        if (previousTarget) inputs[0] = previousTarget;
        shader.bind({...state,uniforms,textures:inputs.map(i=>i.texture),textureSizes:inputs.map(i=>i.size)});
        gl.bindVertexArray(shape.vao);
        gl.drawElements(gl.TRIANGLES,shape.count,gl.UNSIGNED_INT,0);
    }
    function canvasPoint([x,y]) {
        const box = canvas.getBoundingClientRect();
        return [clamp((x*innerWidth-box.left)/box.width),clamp((y*innerHeight-box.top)/box.height)];
    }
    function render(delta) {
        gl.bindFramebuffer(gl.FRAMEBUFFER,null);
        gl.viewport(0,0,canvas.width,canvas.height);
        gl.clearColor(...scene.background.slice(0,3),1);
        gl.clear(gl.COLOR_BUFFER_BIT | gl.DEPTH_BUFFER_BIT);
        const camera = scene.camera || {};
        const mouse = canvasPoint(cursor);
        const dx = 2*mouse[0]-1, dy = 1-2*mouse[1];
        const eye = [...(camera.eye || [0,0,5])];
        eye[0] += dx*(camera.parallax || 0);
        eye[1] += dy*(camera.parallax || 0);
        const view = lookAt(eye,camera.center || origin,camera.up || [0,1,0]);
        const common = {time,delta,frame:frame++,resolution:[canvas.width,canvas.height],
                        mouse,click:click && canvasPoint(click),down,audio,eye,light:scene.light};
        for (const {layer,mesh,parts,effects} of layers) {
            let source;
            if (effects.length) source = target(0);
            else composite(layer.blend);
            if (mesh) gl.enable(gl.DEPTH_TEST);
            else gl.disable(gl.DEPTH_TEST);
            const state = {...common,...transform(layer,dx,dy),view:mesh ? view : identity,
                           projection:mesh ? projection : ortho};
            state.mvp = mul(state.projection,mul(state.view,state.model));
            for (const part of parts) draw(part.shape,part.surface,{...state,color:part.color});
            if (!source) continue;
            gl.disable(gl.DEPTH_TEST);
            const post = {...common,model:identity,mvp:identity,projection:identity,view:identity,
                          normalMatrix:[1,0,0,0,1,0,0,0,1],color:white};
            for (const [i,effect] of effects.entries()) {
                let next;
                if (i+1 === effects.length) composite(layer.blend);
                else next = target((i+1)%2);
                draw(screen,effect,post,source);
                source = next;
            }
        }
    }
    function resize() {
        if (!initialized || closed) return;
        const sx = innerWidth/scene.width, sy = innerHeight/scene.height;
        const factor = mode === 1 ? Math.min(sx,sy) : Math.max(sx,sy);
        const w = mode === 2 ? innerWidth : scene.width*factor;
        const h = mode === 2 ? innerHeight : scene.height*factor;
        if (!w || !h) return;
        // Center the canvas itself so gl_FragCoord, UVs and pointer coordinates
        // agree under both cropping and letterboxing. Bound intermediate buffers.
        const ratio = Math.min(devicePixelRatio || 1,maxSide/w,maxSide/h,Math.sqrt(4194304/(w*h)));
        const width = Math.max(1,Math.round(w*ratio)), height = Math.max(1,Math.round(h*ratio));
        canvas.style.width = w+"px";
        canvas.style.height = h+"px";
        if (canvas.width !== width) canvas.width = width;
        if (canvas.height !== height) canvas.height = height;
        request();
    }
    function request() {
        if (!scheduled && initialized && !closed && !paused) scheduled = requestAnimationFrame(tick);
    }
    function tick(now) {
        scheduled = 0;
        if (paused || closed) return;
        if (previous !== undefined && now - previous < 32) return request();
        const delta = previous === undefined ? 0 : Math.min(.2,(now-previous)/1000);
        time += delta;
        previous = now;
        try {
            render(delta);
            if (api.status === "loading") {
                if (gl.getError() !== gl.NO_ERROR) throw Error("WebGL failed to render this scene.");
                api.status = "ready";
            }
            if (moving) request();
        } catch (error) { fail(error); }
    }
    async function start(data) {
        if (canvas || closed) return;
        try {
            const {width,height,camera,light,background} = data;
            scene = {width,height,camera,light,background};
            canvas = document.querySelector("canvas") || document.createElement("canvas");
            Object.assign(canvas.style,{position:"fixed",left:"50%",top:"50%",transform:"translate(-50%,-50%)"});
            if (!canvas.isConnected) document.body.appendChild(canvas);
            canvas.addEventListener("webglcontextlost",() => fail(Error("WebGL context lost. Reopen this scene.")));
            gl = canvas.getContext("webgl2",{alpha:false,depth:true,antialias:true,powerPreference:"low-power"});
            if (!gl) throw Error("This scene needs a working WebGL 2 graphics driver.");
            maxSide = Math.min(gl.getParameter(gl.MAX_TEXTURE_SIZE),gl.getParameter(gl.MAX_RENDERBUFFER_SIZE),
                               ...gl.getParameter(gl.MAX_VIEWPORT_DIMS));
            projection = perspective(scene.camera || {},scene.width/scene.height);
            ortho = [2/scene.width,0,0,0, 0,2/scene.height,0,0, 0,0,-1/65536,0, -1,-1,0,1];
            quad = rectangle(false);
            screen = rectangle(true);
            for (const layer of data.layers) {
                if (closed) return;
                try { await prepare(layer); }
                catch (error) { skip(error); }
            }
            if (closed) return;
            programs.clear();
            textures.clear();
            if (!layers.length) throw Error(api.warning || "No drawable layers.");
            initialized = true;
            addEventListener("resize",resize);
            resize();
        } catch (error) { fail(error); }
    }
    const api = {
        status:"loading", skipped:0, warning:"", usesAudio:false, start, stop,
        pointer(x,y,pressed=false) {
            cursor = [clamp(x),clamp(y)];
            if (pressed) click = cursor;
            down = !!pressed;
            request();
        },
        audio(values) {
            for (let i=0; i<audio.length; ++i) audio[i] = clamp(values[i]);
            if (api.usesAudio) request();
        },
        fit(value) { mode = value; resize(); },
        pause(value) {
            if (paused === !!value) return;
            paused = !!value;
            previous = undefined;
            if (paused) { cancelAnimationFrame(scheduled); scheduled = 0; }
            else request();
        }
    };
    addEventListener("pagehide",stop,{once:true});
    return api;
})();
