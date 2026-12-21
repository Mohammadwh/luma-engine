// Rebuild Luma's standalone scene fixture with Node and @napi-rs/canvas 0.1.100.
// No runtime dependency on Node, the internet or a Wallpaper Engine install.
import { createRequire } from 'node:module'
import { mkdirSync, writeFileSync } from 'node:fs'
const { createCanvas, loadImage } = createRequire(import.meta.url)('@napi-rs/canvas')
const out = new URL('../desktop/interactive/moonlit-pines/', import.meta.url)
mkdirSync(out, { recursive: true })
const save = (name, value) => writeFileSync(new URL(name, out), value)
const W = 1600, H = 900, horizon = 564, moon = 937
const width = W + 96, height = H + 64
let seed = 33789
const rand = () => (seed = (Math.imul(seed, 1664525) + 1013904223) >>> 0) / 4294967296
const { sin, cos, exp, PI } = Math
const textures = []
let ctx

// All the cards have overscan to accommodate the mouse and timeline motion.
function card(name, depth, animation = {}) {
    const surface = createCanvas(width, height)
    ctx = surface.getContext('2d')
    ctx.translate(48, 32)
    textures.push({ name, depth, surface, animation })
}
function gradient(top, bottom, ...colors) {
    const g = ctx.createLinearGradient(0, top, 0, bottom)
    colors.forEach((c, i) => g.addColorStop(i / (colors.length - 1), c))
    return g
}
function rect(x, y, w, h, color) {
    ctx.fillStyle = color
    ctx.fillRect(x, y, w, h)
}
function dot(x, y, r, color) {
    ctx.fillStyle = color
    ctx.beginPath()
    ctx.arc(x, y, r, 0, 2 * PI)
    ctx.fill()
}
function glow(x, y, rx, ry, color) {
    ctx.save()
    ctx.translate(x, y)
    ctx.scale(rx, ry)
    const g = ctx.createRadialGradient(0, 0, 0, 0, 0, 1)
    g.addColorStop(0, color)
    g.addColorStop(1, color.slice(0, 7) + '00')
    dot(0, 0, 1, g)
    ctx.restore()
}
function shape(vertices, paint) {
    ctx.fillStyle = paint
    ctx.beginPath()
    for (const [x, y] of vertices) ctx.lineTo(x, y)
    ctx.closePath()
    ctx.fill()
}

// Layered non-repeating boughs with ragged, tapering tips.
function pine(x, y, h, color) {
    const drift = h * (rand() - .5) * .08, span = h * (.095 + .085 * rand())
    const crown = y - h
    const base = x + drift
    shape([[base,crown], [x-h*.015,y+h*.03], [x+h*.014,y+h*.03]], color)
    for (const side of [-1, 1]) {
        for (let t = .01; t < .82; t += .038 + rand() * .045) {
            const center = base - t * drift
            const spread = side * span * (1 - (1-t)**2) * (.47 + rand() * .65)
            const b = crown + t * h
            const pts = [[center, b], [center + .2 * spread, b + h*.055]]
            for (let j = 1; j <= 7; j++) {
                const v = j / 7
                const z = b + h * (.045 + v * .094 + rand() * .02)
                pts.push([center + spread * v, z], [center + spread * (v + .13), z + h * (.018 + rand() * .035)])
            }
            pts.push([center + spread*.33, b + h*.138], [center, b + h*.105])
            shape(pts, color)
        }
    }
}
function ripple(x, y, radius, reach, color, n) {
    for (let i = 0; i < n; i++) {
        const f = rand(), dx = (rand()+rand()-1) * radius * (.18+f)
        ctx.globalAlpha = rand() * .75 * (1-f)
        rect(x+dx, y+f*reach, 1+(1+f*6)*rand()*5, .5+rand()*1.5, color)
    }
    ctx.globalAlpha = 1
}
function animate(channel, first, last, length) {
    return { animation: { options:{ fps:24, length, mode:'mirror' },
        ['c'+channel]:[{frame:0, value:first},{frame:length, value:last}] } }
}
const breathe = (a,b,d) => ({alpha:{value:a,...animate(0,a,b,d)}})
const float = (a,b,d) => ({origin:{value:'800 450 0', ...animate(0,a,b,d)}})

card('night',0)
rect(-48,-32,width,height,gradient(-32,570,'#060d28','#0d264a','#165378','#4098ab','#ade2d8'))
glow(902,399,741,438,'#43e6d355')
glow(110,200,650,490,'#39134950')
for (let i=0;i<1550;i++) {
    const x = rand()*W, y = rand()*496, r = .28 + 1.05 * rand()**6
    ctx.globalAlpha = (.17 + .62*rand()) * (1-y/560)
    dot(x,y,r,'#dcfaff')
    if (r>1.19) glow(x,y,r*7,r*7,'#bbdeff7f')
}
ctx.globalAlpha = 1
// A diffuse folded ribbon of light, deliberately behind the ridgeline.
for (let x = -48; x <= W+48; x+=2) {
    const y = 208 + 80*sin(x/275) + 41*sin(x/129) + 11*cos(x/58)
    const length = 194+99*sin(x/156)+rand()*20
    ctx.globalAlpha = (.35+.15*sin(x/244))*(.83+.17*rand())
    rect(x, y-length, 2, length+40,gradient(y-length,y+40,'#34d9d800','#2ceddd11','#72ffc644','#3dffce80','#42ead700'))
}
ctx.globalAlpha = 1
glow(moon,232,310,310,'#8decf248')
glow(moon,232,103,103,'#dcffff77')
glow(moon,232,56,56,'#e3ffffbb')
dot(moon,232,39,gradient(193,271,'#ffffff','#e2fff8','#bbebec'))
for (let j=0;j<50;j++) {
    const a = rand()*PI*2, r=rand()*32
    dot(moon+r*cos(a),232+r*sin(a),rand()*5,'#53b3cb17')
}

// Successive ridges recede into the pale atmospheric layer above the lake.
for (let k=0;k<4;k++) {
    const ridge = []
    let drift = 0
    for(let x=-50;x<=W+50;x+=3) {
        drift = drift*.97 + (rand()-.5)*6
        const y = 344+k*57+sin(x/152+2.8*k)*44+sin(x/51+4*k)*13+drift + 88*exp(-((x-870)**2)/99200)
        ridge.push([x,Math.min(558,y)])
    }
    const top = ['#357c95','#216280','#164769','#103859'][k]
    shape([...ridge,[W+50,580],[-50,580]],gradient(278+k*65,577,top,'#5394a6'))
    if (k>1) for (const [x,y] of ridge) pine(x,y+6,6+rand()*(k*6),top+'aa')
    glow(moon,530,580,128,'#b2f3ec66')
}
for (let j=0;j<32;j++) glow(320+rand()*1160,497+rand()*68,40+rand()*350,2+rand()*10,'#b8eeff28')
rect(-48,horizon,width,400,gradient(horizon,935,'#80c2cf','#35799a','#144266','#0a1e3a','#070f24'))
// Scanline mirror of the ridge colors with wind-driven surface ripples.
const mountains = createCanvas(width, horizon+32)
mountains.getContext('2d').drawImage(ctx.canvas,0,0)
for (let i=0;i<355;i+=2) {
    ctx.globalAlpha=.56*(1-i/355)
    ctx.drawImage(mountains, 0,horizon+29-i*.85,width,2,-48+(rand()-.5)*(4+i*.09),horizon+i,width,2)
}
ctx.globalAlpha=1
for(let j=0;j<3900;j++) {
    const f=rand()
    rect(rand()*width-48, horizon+380*f, 1+rand()*(11+55*f),.5+rand(),rand()<.5?'#9fcded14':'#0b225420')
}
glow(moon,626,90,212,'#76eaff66')
ripple(moon,horizon,85,313,'#bdf2fc',500)

card('silver',0,breathe(.28,1,67))
ripple(moon,horizon,50,246,'#ffffff',320)
for(let j=0;j<26;j++) {
    const x=rand()*W,y=rand()*290
    glow(x,y,9,9,'#7edbff55')
    glow(x,y,1.05,5,'#ffffff')
    glow(x,y,4,1.05,'#ffffff')
}

function shore(x0, len, side, y, size, color) {
    const coastline = [[x0,y]]
    for(let i=0;i<len;i+=2+size*.024) {
        const f=i/len, x=x0+side*i
        const base=y - size*(.33*f + .05*sin(i/27)+.09*sin(f*12))*f
        coastline.push([x,base])
        pine(x,base+size*.05, size*(.11+f**.8)*(.31+rand()*.68),color)
    }
    shape([...coastline,[x0+side*len,y+6],[x0,y+2]],color)
    for(let i=0;i<len;i+=3) {
        const f=i/len, x=x0+side*i
        const v=size*(.2+f)*(.1+rand()*.45)
        rect(x,y,4,v,gradient(y,y+v,color,color+'00'))
    }
}
card('forest',.3)
shore(780,860,-1,582,147,'#164263')
shore(1094,632,1,579,172,'#153951')
glow(818,565,454,62,'#99dfef52')
shore(508,582,-1,619,227,'#0c2741')
shore(1170,580,1,610,216,'#0a2a43')
// A single cabin with its warm light reflected between two shorelines.
const hx=1214,hy=602
rect(hx-21,hy-21,42,24,'#071c30')
shape([[hx-28,hy-18],[hx-11,hy-37],[hx+14,hy-37],[hx+30,hy-18]],'#0a172b')
shape([[hx-26,hy-21],[hx-11,hy-37],[hx+14,hy-37],[hx-10,hy-34]],'#90d7e1')
glow(hx,hy-10,74,43,'#ffad5657')
for(const dx of [-16,-10,5,11]) rect(hx+dx,hy-15,4,9,'#ffe6a3')
glow(hx,hy-9,27,19,'#ffc76877')
ripple(hx,hy+11,43,125,'#ffbb62',133)

card('mist',.53,float(775,825,310))
for(let i=0;i<41;i++) glow(rand()*1350+140,583+rand()*80,130+rand()*220,3+rand()*18,'#a2d3ed19')
card('pines',1.24)
for(const side of [1,-1]){
    const edge=side>0?-52:1652
    const len=side>0?602:539
    for(let row=0;row<3;row++){
        const shore=[]
        const paint=['#09223b','#07172b','#040e20'][row]
        for(let i=0;i<len;i+=7+row*6){
            const f=i/len, x=edge+side*i
            const y=823+f*120-(1-f)**2*(133-row*54)+sin(f*11)*16
            shore.push([x,y])
            pine(x,y+8, (34+rand()*83+239*(1-f)**2)*(1.25-.25*row),paint)
        }
        shape([...shore,[edge+side*len,960],[edge,960]],paint)
    }
}
for(const [x,y,h] of [[-20,811,735],[125,835,549],[247,859,388],[350,910,251],[1349,891,345],[1504,854,646],[1605,805,767]])
    pine(x,y,h,'#040e20')
card('sparks',1.46,{...breathe(.28,.96,91),...float(791,810,144)})
for(let i=0;i<41;i++) {
    const x=rand()<.5?rand()*450:1250+rand()*360, y=724+rand()*213, r=rand()*1.65
    glow(x,y,r*7,r*7,'#ffa02677')
    dot(x,y,r,'#ffe39a')
}

// A PKGV directory uses little-endian lengths and offsets into the data section.
const entries = new Map()
const scene = {general:{orthogonalprojection:{width:W,height:H},cameraparallax:true,
    cameraparallaxamount:.026,cameraparallaxmouseinfluence:1,clearcolor:'0.01 0.04 0.11'},objects:[]}
const preview = createCanvas(960,540)
const json = (path,obj) => entries.set(path,Buffer.from(JSON.stringify(obj)))
for(const {name,depth,surface,animation} of textures) {
    const model='models/'+name+'.json', material='materials/'+name+'.json'
    // Soft particles and fog do not need a full-screen texture allocation.
    const ratio = ({ mist:.25, sparks:.5, silver:.75, forest:.75, pines:.875 })[name] || 1
    const texture = createCanvas(Math.round(width * ratio), Math.round(height * ratio))
    const painter = texture.getContext('2d')
    painter.imageSmoothingQuality = 'high'
    painter.drawImage(surface,0,0,texture.width,texture.height)
    const data = texture.toBuffer('image/webp',82)
    scene.objects.push({id:scene.objects.length+1,name,image:model,origin:'800 450 0',
        size:width+' '+height,parallaxDepth:depth+' '+depth,...animation})
    json(model,{material})
    json(material,{passes:[{textures:[name],blending:'translucent'}]})
    entries.set('materials/'+name+'.webp',data)
    preview.getContext('2d').drawImage(await loadImage(data),-48*.6,-32*.6,width*.6,height*.6)
}
json('scene.json',scene)
const u32 = n => { const b=Buffer.alloc(4); b.writeUInt32LE(n); return b }
const string = s => Buffer.concat([u32(Buffer.byteLength(s)),Buffer.from(s)])
const header = [string('PKGV0001'),u32(entries.size)]
let offset = 0
for (const [file,data] of entries) {
    header.push(string(file),u32(offset),u32(data.length))
    offset+=data.length
}
save('scene.pkg',Buffer.concat([...header,...entries.values()]))
save('preview.webp',preview.toBuffer('image/webp',87))
save('project.json',JSON.stringify({type:'scene',title:'Moonlit Pines',author:'Luma',
    file:'scene.pkg',preview:'preview.webp'},null,2)+'\n')
