// WebGL2 drawing. glTF space is right-handed, so game Z is negated on the way in.
'use strict';
const M4 = {
  mul(a, b) { const o = new Float32Array(16); for (let c = 0; c < 4; c++) for (let r = 0; r < 4; r++) { let s = 0; for (let k = 0; k < 4; k++) s += a[k * 4 + r] * b[c * 4 + k]; o[c * 4 + r] = s; } return o; },
  trs(x, y, z, yaw = 0, roll = 0, sx = 1, sy = sx, sz = sx, pitch = 0) {
    const c = Math.cos(yaw), s = Math.sin(yaw), a = Math.cos(roll), b = Math.sin(roll), Y = new Float32Array([c, 0, -s, 0, 0, 1, 0, 0, s, 0, c, 0, x, y, z, 1]);
    const p = Math.cos(pitch), q = Math.sin(pitch), R = new Float32Array([sx, 0, 0, 0, 0, a * sy, b * sy, 0, 0, -b * sz, a * sz, 0, 0, 0, 0, 1]);
    return M4.mul(pitch ? M4.mul(Y, new Float32Array([p, q, 0, 0, -q, p, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1])) : Y, R);
  },
  persp(f, asp, n, F) { const t = 1 / Math.tan(f / 2); return new Float32Array([t / asp, 0, 0, 0, 0, t, 0, 0, 0, 0, (F + n) / (n - F), -1, 0, 0, 2 * F * n / (n - F), 0]); },
  look(e, t) {
    const n = v => { const l = Math.hypot(...v); return v.map(q => q / l); }, X = (a, b) => [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]], D = (a, b) => a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
    const z = n([e[0] - t[0], e[1] - t[1], e[2] - t[2]]), x = n(X([0, 1, 0], z)), y = X(z, x);
    return new Float32Array([x[0], y[0], z[0], 0, x[1], y[1], z[1], 0, x[2], y[2], z[2], 0, -D(x, e), -D(y, e), -D(z, e), 1]);
  }
};
// Lighting follows the original: light is worked out per vertex, clamped to full brightness, then multiplied with the texture
// (EXE 0x456450). Everything below the water line loses light with depth, by subtraction (EXE 0x41F320).
const VS = `#version 300 es
layout(location=0) in vec3 p; layout(location=1) in vec3 n; layout(location=2) in vec2 t; layout(location=3) in vec3 m0; layout(location=4) in vec3 m1;
uniform mat4 VP, M; uniform vec2 W; uniform vec4 uvm; uniform vec3 amb, sun, sunDir, ship, shipCol, sway; uniform highp vec3 focus; uniform highp vec2 fogR; uniform float shipR, sec; out float skyF; out vec2 uv; out vec3 Li; out vec3 P;
void main(){
  vec4 q=M*vec4(p+m0*W.x+m1*W.y,1.); vec3 N=normalize(mat3(M)*n+vec3(0.,1e-6,0.));
  Li=amb+sun*max(0.,dot(N,sunDir));
  if(shipR>0.){ vec3 d=ship-q.xyz; float l=length(d); if(l<shipR) Li+=shipCol*(1.-l/shipR)*max(0.,dot(N,d/max(l,1e-4))); }  // EXE 0x456650
  Li=min(Li,vec3(1.));
  if(q.y<-.001){ float h=sec+q.x*1.7+q.z*2.3; q.x+=sway.x*sin(h); q.y+=sway.y*sin(h); q.z+=sway.z*cos(h); }
  P=q.xyz; skyF=clamp((distance(P,focus)-fogR.x)/(fogR.y-fogR.x),0.,1.); uv=t*uvm.xy+uvm.zw; gl_Position=VP*q; }`;
// Fog and water are measured from the point the camera looks at, not from the camera (EXE 0x45AC60, 0x41EFD0).
// mode 0 lit, 2 additive effect, 3 water sheet, 4 sky, 5 additive sky layer, 6 caustics, 7 plain (map)
const FS = `#version 300 es
precision highp float; in vec2 uv; in vec3 Li; in vec3 P; in float skyF; uniform sampler2D T; uniform vec4 col; uniform vec3 fog, wa, focus; uniform vec2 fogR; uniform int mode; uniform float cut, deep; out vec4 o;
void main(){
  float d=distance(P,focus), f=clamp((d-fogR.x)/(fogR.y-fogR.x),0.,1.);
  if(mode==3){ float a=clamp((wa.x+d/wa.y*wa.z)/255.,0.,1.); o=vec4(mix(col.rgb*Li,fog,f),a); return; }  // EXE 0x43B290, 0x41EFD0: clear near the ship, solid further off
  if(mode==4||mode==5) f=skyF;
  vec4 c=texture(T,uv); if(c.a<cut) discard; c*=col;
  if(mode==7){ o=c; return; }
  if(mode==6){ if(P.y>-.002) discard; o=vec4(c.rgb*c.a*(1.-f),1.); return; }
  if(mode==2){ o=vec4(c.rgb*c.a*(1.-f),1.); return; }
  if(mode==5){ o=vec4(mix(c.rgb*c.a,fog*col.a,f),1.); return; }   // the fog colour is added a second time here, which makes the bright horizon
  if(mode==0){ vec3 l=Li; if(P.y<0.) l=max(vec3(0.),l-min(-P.y,deep)/deep); c.rgb*=l; }
  o=vec4(mix(c.rgb,fog,f),c.a); }`;

class Renderer {
  constructor(canvas, test) {
    const gl = this.gl = canvas.getContext('webgl2', { alpha: false, antialias: true, preserveDrawingBuffer: test }); if (!gl) throw Error('This browser has no WebGL2.');
    this.canvas = canvas; this.models = {}; this.calls = 0;
    const pr = gl.createProgram(); for (const [k, s] of [[gl.VERTEX_SHADER, VS], [gl.FRAGMENT_SHADER, FS]]) { const h = gl.createShader(k); gl.shaderSource(h, s); gl.compileShader(h); if (!gl.getShaderParameter(h, gl.COMPILE_STATUS)) throw Error(gl.getShaderInfoLog(h)); gl.attachShader(pr, h); }
    gl.linkProgram(pr); gl.useProgram(pr); this.u = {}; for (const n of ['VP', 'M', 'W', 'uvm', 'T', 'col', 'amb', 'sun', 'sunDir', 'ship', 'shipCol', 'shipR', 'sway', 'sec', 'fog', 'fogR', 'wa', 'focus', 'deep', 'mode', 'cut']) this.u[n] = gl.getUniformLocation(pr, n);
    this.aniso = gl.getExtension('EXT_texture_filter_anisotropic'); this.white = this.texture(null); gl.enable(gl.DEPTH_TEST); gl.depthFunc(gl.LEQUAL);
    this.sheet = this.mesh(new Float32Array([-1, 0, -1, 1, 0, -1, -1, 0, 1, 1, 0, 1]), new Float32Array([0, 1, 0, 0, 1, 0, 0, 1, 0, 0, 1, 0]), new Float32Array(8), new Uint32Array([0, 2, 1, 1, 2, 3]));
  }
  texture(img, wrap = 10497) {
    const gl = this.gl, t = gl.createTexture(); gl.bindTexture(gl.TEXTURE_2D, t); gl.pixelStorei(gl.UNPACK_PREMULTIPLY_ALPHA_WEBGL, false);
    if (img) gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA, gl.RGBA, gl.UNSIGNED_BYTE, img); else gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA, 1, 1, 0, gl.RGBA, gl.UNSIGNED_BYTE, new Uint8Array([255, 255, 255, 255]));
    gl.generateMipmap(gl.TEXTURE_2D); gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.LINEAR_MIPMAP_LINEAR); if (this.aniso) gl.texParameterf(gl.TEXTURE_2D, this.aniso.TEXTURE_MAX_ANISOTROPY_EXT, 8); gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_S, wrap); gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_T, wrap); return t;
  }
  mesh(pos, nrm, uv, idx, targets) {
    const gl = this.gl, vao = gl.createVertexArray(); gl.bindVertexArray(vao);
    const buf = (loc, d, n) => { const b = gl.createBuffer(); gl.bindBuffer(gl.ARRAY_BUFFER, b); gl.bufferData(gl.ARRAY_BUFFER, d, gl.STATIC_DRAW); if (loc >= 0) { gl.enableVertexAttribArray(loc); gl.vertexAttribPointer(loc, n, gl.FLOAT, false, 0, 0); } return b; };
    buf(0, pos, 3); if (nrm) buf(1, nrm, 3); if (uv) buf(2, uv, 2); const morph = targets && targets.map(t => buf(-1, t, 3));
    const e = gl.createBuffer(); gl.bindBuffer(gl.ELEMENT_ARRAY_BUFFER, e); gl.bufferData(gl.ELEMENT_ARRAY_BUFFER, idx, gl.STATIC_DRAW); gl.bindVertexArray(null); return { vao, count: idx.length, morph };
  }
  async load(name) {
    if (this.models[name.toLowerCase()]) return this.models[name.toLowerCase()];
    const res = await fetch('/data/models/' + encodeURIComponent(name) + '.glb'); if (!res.ok) throw Error('Missing model ' + name);
    const ab = await res.arrayBuffer(), dv = new DataView(ab), jl = dv.getUint32(12, true), J = JSON.parse(new TextDecoder().decode(new Uint8Array(ab, 20, jl))), B = 28 + jl;
    const acc = i => { const a = J.accessors[i], v = J.bufferViews[a.bufferView], n = { SCALAR: 1, VEC2: 2, VEC3: 3 }[a.type]; return new (a.componentType === 5125 ? Uint32Array : Float32Array)(ab.slice(B + v.byteOffset, B + v.byteOffset + 4 * n * a.count)); };
    const mats = await Promise.all((J.materials || []).map(async m => {
      const p = m.pbrMetallicRoughness, r = { blend: m.extras.blend, flags: parseInt(m.extras.flags), col: p.baseColorFactor || [1, 1, 1, 1], tex: this.white };
      if (p.baseColorTexture) { const t = J.textures[p.baseColorTexture.index], v = J.bufferViews[J.images[t.source].bufferView]; const bm = await createImageBitmap(new Blob([new Uint8Array(ab, B + v.byteOffset, v.byteLength)], { type: 'image/png' }), { premultiplyAlpha: 'none', colorSpaceConversion: 'none' }); r.tex = this.texture(bm, J.samplers[t.sampler].wrapS); let h = v.byteLength; for (const q of new Uint8Array(ab, B + v.byteOffset, v.byteLength)) h = Math.imul(h ^ q, 16777619); r.key = h + r.col.join() + r.flags; }
      return r;
    }));
    const lo = [1e9, 1e9, 1e9], hi = [-1e9, -1e9, -1e9]; let tris = [];
    const nodes = J.nodes.map(n => ({ name: n.name, t: n.translation || [0, 0, 0], kind: parseInt((n.extras || {}).kind || '0x0'), prims: n.mesh === undefined ? [] : J.meshes[n.mesh].primitives.map(p => {
      const pos = acc(p.attributes.POSITION), idx = acc(p.indices), T = n.translation || [0, 0, 0]; for (let i = 0; i < pos.length; i++) { const v = pos[i] + T[i % 3]; lo[i % 3] = Math.min(lo[i % 3], v); hi[i % 3] = Math.max(hi[i % 3], v); }
      const nrm = acc(p.attributes.NORMAL), uv = p.attributes.TEXCOORD_0 === undefined ? null : acc(p.attributes.TEXCOORD_0); tris.push({ pos, idx, nrm, uv, T, mat: p.material, morph: !!p.targets }); return { mat: p.material, ...this.mesh(pos, nrm, uv, idx, p.targets && p.targets.map(t => acc(t.POSITION))) };
    }) }));
    return this.models[name.toLowerCase()] = { name, nodes, mats, lo, hi, tris, deck: J.nodes.length && J.nodes[0].mesh !== undefined ? J.accessors[J.meshes[J.nodes[0].mesh].primitives[0].attributes.POSITION].max[1] : 0, swap: !!J.animations && !J.meshes[0].weights, flip: mats.length > 1 && mats.every(m => m.flags & 0x20) };
  }
  begin(cam, L, time) {
    const gl = this.gl, c = this.canvas, d = window.devicePixelRatio || 1, w = Math.round(c.clientWidth * d), h = Math.round(c.clientHeight * d); if (c.width !== w || c.height !== h) { c.width = w; c.height = h; }
    gl.viewport(0, 0, w, h); gl.depthMask(true); gl.clearColor(...L.fog, 1); gl.clear(gl.COLOR_BUFFER_BIT | gl.DEPTH_BUFFER_BIT);
    this.size = [w, h]; this.L = L; const u = this.u; this.camera(M4.persp(cam.fov, w / h, .1, 400), M4.look(cam.eye, cam.at));
    gl.uniform3fv(u.sun, L.sun); gl.uniform3fv(u.sunDir, L.dir); gl.uniform3fv(u.fog, L.fog); gl.uniform2fv(u.fogR, L.range); gl.uniform1f(u.sec, L.swaySpeed * time);
    gl.uniform1f(u.deep, L.deep); gl.uniform3fv(u.wa, L.water.alpha); gl.uniform3fv(u.ship, L.ship.at); gl.uniform3fv(u.shipCol, L.ship.col); gl.uniform4f(u.uvm, 1, 1, 0, 0); gl.uniform2f(u.W, 0, 0); gl.uniform3fv(u.focus, cam.at); this.lights(false); this.later = []; this.calls = 0;
  }
  camera(P, V) { this.gl.uniformMatrix4fv(this.u.VP, false, M4.mul(P, V)); }
  // Terrain and objects have different ambient light, and only the terrain is lit by the player's ship (EXE 0x41F870)
  lights(terrain) { const u = this.u; this.gl.uniform3fv(u.amb, terrain ? this.L.amb : this.L.ambObj); this.gl.uniform1f(u.shipR, terrain ? this.L.ship.radius : 0); this.gl.uniform3fv(u.sway, terrain ? this.L.sway : [0, 0, 0]); }  // only the sea bed sways, never ships or buildings
  // opt: node(n) -> extra matrix or null to hide, frame, tint, mode, blend
  draw(m, M, opt = {}, late = false) {
    const gl = this.gl, u = this.u;
    m.nodes.forEach((n, k) => {
      if (m.swap && k !== (opt.frame || 0) % m.nodes.length) return; let N = M;
      if (n.t[0] || n.t[1] || n.t[2]) N = M4.mul(N, M4.trs(...n.t)); if (opt.node) { const e = opt.node(n, k); if (e) N = M4.mul(N, e); }
      for (const p of n.prims) {
        let mt = m.mats[m.flip ? (opt.frame || 0) % m.mats.length : p.mat]; const blend = opt.blend || mt.blend, tr = blend === 'additive' || blend === 'alpha';
        if (tr && !late) { this.later.push([{ ...m, nodes: [{ ...n, t: [0, 0, 0], prims: [p] }], swap: false }, N, { ...opt, node: null }]); continue; }
        if (opt.tex) mt = { ...mt, tex: opt.tex }; gl.uniform1i(u.mode, opt.mode !== undefined ? opt.mode : blend === 'additive' ? 2 : 0); gl.uniform1f(u.cut, blend === 'key' ? .5 : 0); const c = opt.tint || [1, 1, 1, 1]; if (opt.uv) gl.uniform4f(u.uvm, ...opt.uv); gl.uniform4f(u.col, mt.col[0] * c[0], mt.col[1] * c[1], mt.col[2] * c[2], mt.col[3] * c[3]);
        if (tr) { gl.enable(gl.BLEND); gl.depthMask(false); blend === 'additive' ? gl.blendFunc(gl.ONE, gl.ONE) : gl.blendFunc(gl.SRC_ALPHA, gl.ONE_MINUS_SRC_ALPHA); }
        gl.bindTexture(gl.TEXTURE_2D, mt.tex); gl.uniformMatrix4fv(u.M, false, N); gl.bindVertexArray(p.vao);
        if (p.morph) { const F = p.morph.length + 1, f = (opt.anim || 0) % F, a = Math.floor(f), b = (a + 1) % F, w = [a ? 1 - (f - a) : 0, b ? f - a : 0]; [a, b].forEach((q, i) => { if (q) { gl.bindBuffer(gl.ARRAY_BUFFER, p.morph[q - 1]); gl.enableVertexAttribArray(3 + i); gl.vertexAttribPointer(3 + i, 3, gl.FLOAT, false, 0, 0); } else gl.disableVertexAttribArray(3 + i); }); gl.uniform2fv(u.W, w); }
        gl.drawElements(gl.TRIANGLES, p.count, gl.UNSIGNED_INT, 0); this.calls++; if (p.morph) gl.uniform2f(u.W, 0, 0); if (opt.uv) gl.uniform4f(u.uvm, 1, 1, 0, 0); if (tr) { gl.disable(gl.BLEND); gl.depthMask(true); }
      }
    });
  }
  water(focus) {
    const gl = this.gl, u = this.u; gl.enable(gl.BLEND); gl.blendFunc(gl.SRC_ALPHA, gl.ONE_MINUS_SRC_ALPHA); gl.depthMask(false); gl.uniform1i(u.mode, 3); gl.uniform4f(u.col, ...this.L.water.col, 1); gl.uniform3fv(u.amb, this.L.amb); gl.uniform1f(u.shipR, 0); gl.uniform3f(u.sway, 0, 0, 0);
    gl.uniformMatrix4fv(u.M, false, M4.trs(focus[0], .01, focus[2], 0, 0, this.L.water.half)); gl.bindVertexArray(this.sheet.vao); gl.drawElements(gl.TRIANGLES, 6, gl.UNSIGNED_INT, 0); this.calls++; gl.disable(gl.BLEND); gl.depthMask(true); this.lights(false);
  }
  end() { for (const [m, M, o] of this.later) this.draw(m, M, o, true); }
}
