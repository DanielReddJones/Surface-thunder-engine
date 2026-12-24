'use strict';
const Q = new URLSearchParams(location.search), TEST = Q.has('test') && !Q.has('live'), $ = i => document.getElementById(i);
const MSN = Q.get('mission') || 'msn00-00', J = async u => { const r = await fetch(u); if (!r.ok) throw Error('Missing ' + u); return r.json(); };
const strip = s => s.replace(/\.npf$/i, '');
let R, sim, bot, cam, fx = [], T, L, paused = false, started = false, tiles = [], wakes = [], mapPic, art, keys = {}, zoom, view, mapBig = false, msg = [];

function ini(t) { const o = {}; let s; for (const l of t.split(/\r?\n/)) { const a = l.match(/^\[(.+)\]/), b = l.match(/^(\S+)\s*=\s*(\S+)/); if (a) s = o[a[1]] = {}; else if (b && s) s[b[1]] = isNaN(b[2]) ? b[2] : +b[2]; } return o; }

// Tiles are joined into blocks of 4 x 4, and light directions are averaged where tiles meet. The originals differ slightly from
// tile to tile, which shows as hard edges on the dark sea bed at today's resolutions.
const BLOCK = 16; let ground = [];
// Splits triangles that cross the water line, so that the swaying part under water cannot pull on the part above it
function cutAtWater(P) {
  const out = [], made = new Map(), y = i => P.pos[i * 3 + 1], side = i => Math.abs(y(i)) < 1e-4 ? 0 : Math.sign(y(i));
  const cross = (a, b) => {
    if (a > b) [a, b] = [b, a]; const k = a + ',' + b; if (made.has(k)) return made.get(k); const t = y(a) / (y(a) - y(b)), n = P.pos.length / 3;
    for (const [arr, w] of [[P.pos, 3], [P.nrm, 3], [P.uv, 2]]) for (let r = 0; r < w; r++) arr.push(arr[a * w + r] * (1 - t) + arr[b * w + r] * t); P.pos[n * 3 + 1] = 0; made.set(k, n); return n;
  };
  for (let i = 0; i < P.idx.length; i += 3) {
    const v = P.idx.slice(i, i + 3), d = v.map(side); if (!(d.includes(1) && d.includes(-1))) { out.push(...v); continue; }
    for (const s of [1, -1]) { const poly = []; for (let j = 0; j < 3; j++) { const a = v[j], b = v[(j + 1) % 3], p = d[j], q = d[(j + 1) % 3]; if (p === s || p === 0) poly.push(a); if (p * q < 0) poly.push(cross(a, b)); } for (let j = 2; j < poly.length; j++) out.push(poly[0], poly[j - 1], poly[j]); }
  }
  P.idx = out;
}
function joinTiles() {
  const parts = new Map(), at = new Map();
  for (const t of tiles) {
    if (t.m.swap || t.m.flip || t.m.tris.some(q => q.morph)) { ground.push({ x: t.x, z: t.z, r: 3, wet: t.wet, m: t.m, M: t.M }); continue; }
    const M = t.M, bx = Math.floor(t.x / BLOCK), bz = Math.floor(t.z / BLOCK);
    for (const q of t.m.tris) {
      const mat = t.m.mats[q.mat], key = bx + ',' + bz + ',' + t.m.name.slice(0, 2) + '/' + mat.key + mat.blend; let P = parts.get(key); if (!P) parts.set(key, P = { mat, x: (bx + .5) * BLOCK, z: (bz + .5) * BLOCK, wet: false, pos: [], nrm: [], uv: [], idx: [] });
      const base = P.pos.length / 3; P.wet = P.wet || t.wet;
      for (let i = 0; i < q.pos.length; i += 3) {
        const x = q.pos[i] + q.T[0], y = q.pos[i + 1] + q.T[1], z = q.pos[i + 2] + q.T[2], a = q.nrm[i], b = q.nrm[i + 1], c = q.nrm[i + 2], w = [0, 1, 2].map(r => M[r] * x + M[4 + r] * y + M[8 + r] * z + M[12 + r]), n = [0, 1, 2].map(r => M[r] * a + M[4 + r] * b + M[8 + r] * c);
        if (Math.abs(Math.abs(x) - 2) < .02 || Math.abs(Math.abs(z) - 2) < .02) { const k = w.map(v => Math.round(v * 20)).join(); let g = at.get(k); if (!g) at.set(k, g = []); g.push({ P, i: P.nrm.length, n }); }
        P.pos.push(...w); P.nrm.push(...n); P.uv.push(q.uv ? q.uv[i / 3 * 2] : 0, q.uv ? q.uv[i / 3 * 2 + 1] : 0);
      }
      for (const j of q.idx) P.idx.push(base + j);
    }
  }
  for (const g of at.values()) if (g.length > 1) for (const e of g) { const s = [0, 0, 0]; for (const o of g) if (e.n[0] * o.n[0] + e.n[1] * o.n[1] + e.n[2] * o.n[2] > .6) for (let r = 0; r < 3; r++) s[r] += o.n[r]; const l = Math.hypot(...s) || 1; for (let r = 0; r < 3; r++) e.P.nrm[e.i + r] = s[r] / l; }
  const I = M4.trs(0, 0, 0); for (const P of parts.values()) cutAtWater(P); for (const P of parts.values()) ground.push({ x: P.x, z: P.z, r: BLOCK * .71, wet: P.wet, M: I, m: { nodes: [{ t: [0, 0, 0], kind: 0, prims: [{ mat: 0, ...R.mesh(new Float32Array(P.pos), new Float32Array(P.nrm), new Float32Array(P.uv), new Uint32Array(P.idx)) }] }], mats: [P.mat] } });
}
function buildTerrain(ms, models) {
  const S = 16, W = 64 * S, H = new Float32Array(W * W).fill(-2), cache = {};
  const profile = (m, k) => cache[k] = cache[k] || (() => { // heights of one tile in glTF space, S x S samples
    const g = new Float32Array(S * S).fill(-9);
    for (const { pos, idx } of m.tris) for (let i = 0; i < idx.length; i += 3) {
      const [a, b, c] = [0, 1, 2].map(q => idx[i + q] * 3), x0 = pos[a], z0 = pos[a + 2], x1 = pos[b], z1 = pos[b + 2], x2 = pos[c], z2 = pos[c + 2], d = (x1 - x0) * (z2 - z0) - (x2 - x0) * (z1 - z0); if (Math.abs(d) < 1e-9) continue;
      for (let v = 0; v < S; v++) for (let u = 0; u < S; u++) { const x = (u + .5) / S * 4 - 2, z = (v + .5) / S * 4 - 2, p = ((x - x0) * (z2 - z0) - (x2 - x0) * (z - z0)) / d, q = ((x1 - x0) * (z - z0) - (x - x0) * (z1 - z0)) / d; if (p >= -1e-4 && q >= -1e-4 && p + q <= 1.0001) g[v * S + u] = Math.max(g[v * S + u], pos[a + 1] * (1 - p - q) + pos[b + 1] * p + pos[c + 1] * q); }
    } return g;
  })();
  ms.terrain.cells.forEach((v, i) => {
    const t = v & 0xfff, r = v >> 12 & 3, f = v >> 14 & 1, x = (i % 64 - 32) * 4 + 2, z = (31 - (i >> 6)) * 4 + 2, m = models[t], g = profile(m, t);   // rows are stored north first (EXE 0x43A394)
    const yaw = (f ? -r : r) * Math.PI / 2, c = Math.round(Math.cos(yaw)), s = Math.round(Math.sin(yaw)); tiles.push({ m, x, z, wet: m.lo[1] < 0, M: M4.trs(x, 0, -z, yaw, 0, f ? -1 : 1, 1, 1) });      // EXE 0x43BCC0
    const bx = (i % 64) * S, bz = (63 - (i >> 6)) * S;
    for (let v2 = 0; v2 < S; v2++) for (let u = 0; u < S; u++) { const X = (u + .5) / S * 4 - 2, Z = -((v2 + .5) / S * 4 - 2); let a = X * c - Z * s; const b = X * s + Z * c; if (f) a = -a; H[(bz + v2) * W + bx + u] = g[clamp(Math.floor((b + 2) / 4 * S), 0, S - 1) * S + clamp(Math.floor((a + 2) / 4 * S), 0, S - 1)]; }
  });
  const height = (x, z) => { const i = Math.floor((x + 128) * 4), j = Math.floor((z + 128) * 4); return i < 0 || j < 0 || i >= W || j >= W ? 1 : H[j * W + i]; };
  joinTiles(); return height;
}

// ---- sound ----
let AC; const SND = {}, vol = { v: .5 };
const EVENT = { gunPlayer: ['GunfireLarge1', 'GunfireLarge2', 'GunfireLarge3'], gunEnemy: ['GunfireMedium1', 'GunfireMedium2'], hit: ['ExplosionSmall1', 'ExplosionSmall2'], explode: ['ExplosionLarge1', 'ExplosionLarge2', 'ExplosionLarge3'], splash: ['SplashLarge1'], raft: ['LifeBoatPickUp'], rescued: ['LifeBoatDropOff'], gateOpen: ['GateOpen'], gateClose: ['GateClose'], crate: ['PowerUp'], whirl: ['Whirlpool'], shark: ['SharkMove'], sharkBite: ['SharkBite1', 'SharkBite2', 'SharkBite3'], playerDied: ['PlayerDie1'], switch: ['FE_Press'], won: ['Halleluiah'] };
async function sound(list, at) {
  if (!AC || TEST) return; let g = vol.v; if (at && at.x !== undefined) { const d = dist(at, sim.player); if (d > 40) return; g *= 1 / (1 + d / 10); }
  const n = list[Math.floor(Math.random() * list.length)]; try { SND[n] = SND[n] || fetch(`/data/sounds/${n}.wav`).then(r => r.arrayBuffer()).then(b => AC.decodeAudioData(b)); const s = AC.createBufferSource(), v = AC.createGain(); s.buffer = await SND[n]; v.gain.value = g; s.connect(v).connect(AC.destination); s.start(); } catch (e) { console.warn('sound', n, e); }
}
const say = (t, ms = 3500) => msg.push({ t, until: performance.now() + ms });

const counts = {};
function onEvent(e, o) {
  counts[e] = (counts[e] || 0) + 1; if (EVENT[e]) sound(EVENT[e], o);
  const add = (m, s, life, y = .3) => fx.push({ m, s, life, t: 0, x: o.x, y: (o.y || 0) + y, z: o.z });
  if (e === 'hit') add('Fireball', 45, 450); if (e === 'dust') add('Fireball', 20, 300); if (e === 'splash') add('Splash3', 2.2, 900, 0); if (e === 'explode') { add('Fireball', 110, 1100, .8); add('Fireball', 80, 900, 1.6); add('BlackSmoke', 14, 2200, 1); }
  if (e === 'brief' && !TEST) { $('brief').hidden = false; paused = true; }
  if (e === 'raft') say(`Life raft aboard. Take it to a friendly port.`); if (e === 'rescued') say(`Rescued: ${sim.rescued}`); if (e === 'gateOpen') say('A gate is opening.'); if (e === 'gateClose') say('A gate has closed.');
  if (e === 'crate') say({ life: 'Extra ship', health: 'Fully repaired', half: 'Repaired', speed: 'Engines improved' }[o]); if (e === 'raftLost') say('A life raft was lost to the sharks.'); if (e === 'reveal' && o.cls === 2) say('Hidden guns!'); if (e === 'released' ) say('Survivors in the water. Hurry!');
  if (e === 'won') end('Mission complete'); if (e === 'lost') end('Mission failed');
}
function end(t) { if (TEST) return; $('endTitle').textContent = t; $('endText').textContent = `Rafts rescued: ${sim.rescued}. Score: ${sim.score.toLocaleString()}. Time: ${(sim.time / 1000).toFixed(0)} s.`; $('end').hidden = false; }

// ---- drawing ----
function turret(p, i) { p.shown = p.shown || p.dirs.map(d => FIRE_ANGLE[d]); p.shown[i] += wrap(FIRE_ANGLE[p.dirs[i]] - p.shown[i]) * .35; return p.shown[i] * D2R; }
// The ship in the whirlpool, t seconds after entering (EXE 0x42D620, 0x42A860): it spins ever faster, slides to the middle and shrinks away in 2 s
function sinking(o) {
  const w = sim.state === 'play' ? null : sim.objs.find(q => q.whirlAt); if (!w) return { x: o.x, z: o.z, turn: 0, size: 1 };
  const t = (sim.time - w.whirlAt) / 1000, m = Math.min(t, 2) * .35; return { x: o.x + (w.x - o.x) * m, z: o.z + (w.z - o.z) * m, turn: 150 * t + 75 * t * t, size: Math.max(0, 1 - t / 2) };
}
function objectDraw(o) {
  const name = strip(!o.alive && o.wreck ? o.wreck : o.model || ''), m = R.models[name.toLowerCase()]; if (!m || o.hidden || o.gone || o.kind === 20 && !o.whirlAt && dist(o, sim.player) > 45) return;
  const y0 = o.y + (o.cls === SHIP && (o.moves || o.kind === KIND.RAFT) ? Math.sin(sim.time / 700 + o.id) * .04 : 0); let y = y0, roll = o.roll || 0, s = 1;
  if (!o.alive && !o.wreck) { const k = (sim.time - o.diedAt) / 3000; if (k > 1) return; y -= k * 1.6; roll += k * 40; }
  let x = o.x, z = o.z, turn = 0; if (o === sim.player) { ({ x, z, turn, size: s } = sinking(o)); if (s <= 0) return; }
  if (o === sim.player && sim.time < o.safeUntil && Math.floor(sim.time / 120) % 2) return;
  const spin = (isCrate(o) ? sim.time / 1400 : 0) + (o.kind === 20 ? sim.time / 400 : 0); if (o.kind === 20) { s = 24; y += .05; }
  let gun = 0; R.draw(m, M4.trs(x, y, -z, (o.h + turn) * D2R + spin, roll * D2R, s, o.kind === 20 ? 1 : s, s), { frame: o.kind === KIND.SWITCH && o.on ? 1 : 0, node: n => {   // Switch.npf: picture 0 is red, 1 is green
    if (o.kind === KIND.GATE && n.kind & 0x80) return M4.trs(0, 0, 0, (n.t[0] > 0 ? 1 : -1) * o.open * 1.65);
    if (o === sim.player) { if (n.kind === 1) return M4.trs(0, 0, 0, turret(o, gun++)); } else if (n.kind & 1 && o.main) return M4.trs(0, 0, 0, (o.aim - o.h) * D2R); if (n.kind & 4) return M4.trs(0, 0, 0, sim.time / 900); return null;
  } });
  drawFlag(o, m);
  if (o.kind === KIND.GATE) for (const [w, k] of [['gate1wallleft', -1], ['gate1wallright', 1]]) if (R.models[w]) R.draw(R.models[w], M4.mul(M4.trs(o.x, y, -o.z, o.h * D2R), M4.trs(k * 3.3, 0, 0)));   // GUESS: spacing
  if (o.kind === KIND.RAFT && o.shark) { const t = (sim.time - o.shark) / 1000, up = Math.min(1, t / 1.5), r = 2.2 - Math.min(1.2, t * .24); for (const side of [0, Math.PI]) { const a = t * 1.5 + side; R.draw(R.models.shark, M4.trs(o.x + Math.cos(a) * r, y - y0 - .02 - (1 - up) * .5, -(o.z + Math.sin(a) * r), a + Math.PI / 2), { frame: Math.floor(sim.time / 60) + (side ? 8 : 0) }); } }   // two sharks (EXE 0x4072E0); GUESS: how they circle
}
// ---- look: every number comes from the mission's own tuning file; the fallbacks are the ones built into the game ----
function look(prefix) {
  const n = (s, k, d) => T[s] && typeof T[s][k] === 'number' ? T[s][k] : d, c = (s, d) => ['Red', 'Green', 'Blue'].map((k, i) => n(s, 'color.' + k, d[i]) / 255);
  const FAR = 64, scale = n('map', 'scale', 200), div = n('map', 'div', 15), base = n('map', 'base', 1);
  view = { near: { dist: n('view', 'minView.dist', 3), pitch: n('view', 'minView.pitch', 13) }, far: { dist: n('view', 'maxView.dist', 7.25), pitch: n('view', 'maxView.pitch', 24) }, ahead: n('view', 'RubberBandRadius', 4) / 2, cull: 48 };
  return { amb: c('ambLightColor', [60, 60, 60]), ambObj: c('ambObjLightColor', [80, 80, 80]), sun: c('mainLightColor', [190, 120, 80]), dir: [2 / 3, 1 / 3, -2 / 3],   // EXE 0x41EDAA: (2, 1, 2)
    fog: ['red', 'green', 'blue'].map((k, i) => n('fog', 'fogColor.' + k, [150, 80, 20][i]) / 255), range: n('fog', 'fogEnable', 1) ? [n('fog', 'fogRange.min', .4) * FAR, n('fog', 'fogRange.max', .65) * FAR] : [1e6, 2e6],
    deep: n('map', 'underwaterFactor', 5), swaySpeed: n('underwater', 'SpeedFactor', .005) * 1000, sway: ['x', 'y', 'z'].map(k => n('underwater', 'SpeedScaleFactor.' + k, k === 'y' ? 0 : .1)),
    ship: { at: [0, 0, 0], off: ['x', 'y', 'z'].map(k => n('shipLight', 'offset.' + k, 0)), radius: n('shipLight', 'radius', 30), col: c('shipLight', [255, 255, 255]) },
    water: { col: { Tr: [0, 222, 255], Ar: [0, 0, 55], Te: [0, 114, 230] }[prefix].map(v => v / 255), alpha: n('map', 'distalpha_on', 1) ? [base, div, scale] : [150, 1, 0], solid: n('map', 'distalpha_on', 1) ? (255 - base) / scale * div : 60, half: 60 },   // colours of the Water*.npf textures
    caustic: { on: n('caustic', 'enabled', 64), u: n('caustic', 'UOffsetFactor', .000035), v: n('caustic', 'VOffsetFactor', .000041) } };
}
// ---- ship wake (EXE 0x42FF70, 0x42B720): foam every 100 ms and bow waves every 250 ms, left where they were made ----
const WAVE = [[1000, 1.5, 55, 3000, 0], [1500, 3, 55, 2500, 0], [3000, 6, 75, 2000, 1], [5000, 10, 100, 1500, 1]];  // faster than, growth per s, fading per s, life, player only
function wakeStep(dt) {
  for (const w of wakes) w.t += dt; wakes = wakes.filter(w => w.t < w.life && w.a - w.fade * w.t / 1000 > 0);
  for (const o of sim.objs) {
    const v = Math.abs(o.speed || 0), me = o === sim.player; if (!v || !o.alive || o.hidden || o.gone || o.cls !== SHIP || o.kind === KIND.RAFT || o.kind === 20 || (me ? sim.state !== 'play' : dist(o, sim.player) > 17)) continue;
    if ((o.foamAt = (o.foamAt || 0) + dt) >= 100) { o.foamAt = 0; wakes.push({ m: 'churn', x: o.x, z: o.z, h: Math.random() * 360, size: 1, grow: v * 1e-4 + .1, a: 150, fade: 55, life: 3000, t: 0 }); }
    if ((o.waveAt = (o.waveAt || 0) + dt) >= 250) { o.waveAt = 0; for (const [min, grow, fade, life, only] of WAVE) if (v > min && (me || !only)) wakes.push({ m: 'wake1', x: o.x, z: o.z, h: o.h - 90, size: .05, grow, a: 150, fade, life, t: 0 }); }
  }
}
function drawWake() { wakes.forEach((w, i) => { const t = w.t / 1000, a = (w.a - w.fade * t) / 255, k = w.size + w.grow * t; R.draw(R.models[w.m], M4.trs(w.x, .02 + (i % 50) * .0004, -w.z, w.h * D2R, 0, k), { blend: 'additive', mode: 2, tint: [1, 1, 1, a] }, true); }); }

let lastFrame;
// The game raises a flag on bases by itself: the lifeboat flag on friendly ports, the enemy's on their docks, shipyards, submarine pens and prisons (EXE 0x43E3C0)
const FLAGGED = { 13: ['enemyflag', 2, .25], 14: ['enemyflag', 2, .25], 15: ['fredonianflag', 1, .25], 16: ['enemyflag', 2, .25], 19: ['enemyflag', 2, .333] };
function drawFlag(o, m) {
  const f = o.cls === SHIP && o.alive && FLAGGED[o.kind]; if (!f || o.side !== f[1] || !R.models[f[0]]) return;
  const d = (m.hi[0] - m.lo[0]) * f[2], h = o.h * D2R; R.draw(R.models[f[0]], M4.trs(o.x - Math.cos(h) * d, o.y + m.deck, -(o.z - Math.sin(h) * d), h + Math.PI / 2), { anim: sim.time / 90 });
}
function frame(now) {
  const p = sim.player, dt = Math.min(100, now - (lastFrame === undefined ? now : lastFrame)); lastFrame = now; if (cam.h === undefined) { cam.h = p.h; cam.x = p.x; cam.z = p.z; }
  const ease = tau => 1 - Math.exp(-dt / tau); cam.h += wrap(p.h - cam.h) * ease(260); cam.x += (p.x - cam.x) * ease(72); cam.z += (p.z - cam.z) * ease(72);
  // Zooming out also raises the camera (EXE 0x434C72): distance and pitch run together between the tuning file's two views
  const a = cam.h * D2R, k = view.near.dist + (view.far.dist - view.near.dist) * zoom, pitch = (view.near.pitch + (view.far.pitch - view.near.pitch) * zoom) * D2R, ahead = view.ahead, top = Q.has('top');
  let at = [cam.x + Math.cos(a) * ahead, 0, -(cam.z + Math.sin(a) * ahead)]; const c = { fov: 2 * Math.atan(.75 / 1.6), at, eye: [at[0] - Math.cos(a) * k * Math.cos(pitch), k * Math.sin(pitch), at[2] + Math.sin(a) * k * Math.cos(pitch)] };   // EXE: focal length is 0.8 x the width of a 4:3 screen
  if (top) { const h = +Q.get('top') || 60; c.eye = [cam.x, h, -cam.z + .01]; c.at = at = [cam.x, 0, -cam.z]; }
  L.ship.at = [p.x + L.ship.off[0], (p.y || 0) + L.ship.off[1], -(p.z + L.ship.off[2])];
  R.begin(c, top ? { ...L, range: [500, 900] } : L, sim.time / 1000); const gl = R.gl, far = top ? 200 : view.cull;
  gl.depthMask(false); gl.disable(gl.DEPTH_TEST); R.draw(R.models.skybackdrop, M4.trs(c.at[0], -1.5, c.at[2], 0, 0, 8.51, 4.1, 8.51), { mode: 4 }); R.draw(R.models.additivesky, M4.trs(c.at[0], -1.5, c.at[2], Math.PI, 0, 8.5, 4, 8.5), { mode: 5, tint: [1, 1, 1, 180 / 255] }, true);   // EXE 0x43A911
  gl.enable(gl.DEPTH_TEST); gl.depthMask(true);
  const fx0 = Math.cos(a), fz0 = Math.sin(a), side = R.size[0] / R.size[1] * .47, seen = (x, z, m) => { const dx = x - at[0], dz = z + at[2], f = dx * fx0 + dz * fz0 + k; return Math.hypot(dx, dz) < far + m - 4 && (top || f > -m && Math.abs(dz * fx0 - dx * fz0) < f * side + m * 1.5 + 2); };
  const shown = ground.filter(t => seen(t.x, t.z, t.r + 1)); R.lights(true); for (const t of shown) R.draw(t.m, t.M);
  if (L.caustic.on) {             // two layers of moving light on everything under water, as far as the water can be seen through (EXE 0x43BE10)
    const ms = sim.time, U = [Math.sin(ms * L.caustic.u), Math.cos(ms * L.caustic.u)], v = ms * L.caustic.v % 1, tint = [1, 1, 1, 50 / 255], o = i => ({ mode: 6, blend: 'additive', tint, tex: R.models['caustic' + (i + 1)].mats[0].tex, uv: [1, 1, U[i], i ? 1 - v : v] }), A = o(0), B = o(1);
    for (const t of shown) if (t.wet && Math.hypot(t.x - at[0], -t.z - at[2]) < L.water.solid + t.r) { R.draw(t.m, t.M, A, true); R.draw(t.m, t.M, B, true); }
  }
  R.lights(false); for (const o of sim.objs) if (o.model && !(isCrate(o) && !o.alive) && seen(o.x, o.z, 5)) objectDraw(o);
  R.water(at); drawWake();
  for (const q of sim.shots) R.draw(R.models.missile, M4.trs(q.x, q.y || q.y0, -q.z, Math.atan2(q.s, q.c) - Math.PI / 2, 0, 1.6));
  for (const f of fx) { const q = f.t / f.life; if (f.m === 'Splash3') R.draw(R.models.splash3, M4.trs(f.x, 0, -f.z, 0, 0, f.s), { frame: Math.floor(q * 99) }); else if (f.m === 'BlackSmoke') R.draw(R.models.blacksmoke, M4.trs(f.x, f.y + q * 1.2, -f.z, a - Math.PI / 2, -pitch, f.s * (.6 + q)), { mode: 7, blend: 'alpha', tint: [.72, .72, .72, Math.min(1, 2 - 2 * q) * .9] }); else R.draw(R.models.fireball, M4.trs(f.x, f.y, -f.z, a - Math.PI / 2, -pitch, f.s), { frame: Math.floor(q * 15), blend: 'additive', mode: 2 }); }
  R.end(); drawMap(); hud();
}
// The mission's own chart in its frame: tilted in the corner and following the ship, or flat and whole (EXE 0x423480, 0x423A40)
function drawMap() {
  if (!mapPic) return; const gl = R.gl, [w, h] = R.size, s = h / 480, p = sim.player, big = mapBig, size = big ? 10 : 4, part = big ? 1 : 4, tilt = (big ? 89.9 : 35) * D2R, cx = big ? w / 2 : w - 640 * s / 7, cy = big ? h / 2 : h - 480 * s / 7;
  const P = M4.persp(2 * Math.atan(240 / 512), w / h, .1, 20); P[8] = -(2 * cx / w - 1); P[9] = -(1 - 2 * cy / h); gl.clear(gl.DEPTH_BUFFER_BIT); R.camera(P, M4.look([0, 4 * Math.sin(tilt), 4 * Math.cos(tilt)], [0, 0, 0]));
  const lim = 128 - 128 / part, mx = clamp(p.x, -lim, lim), mz = clamp(p.z, -lim, lim), o = part * .256 / 256 * size, half = .5 - .5 / part, solid = { mode: 7, blend: 'alpha', tint: [1, 1, 1, 165 / 255] };
  R.draw(mapPic, M4.trs(0, 0, 0, 0, 0, size), { ...solid, uv: [1 / part, 1 / part, half + mx / 256, half - mz / 256] }, true); R.draw(R.models.frame, M4.trs(0, .01, 0, 0, 0, size), solid, true);
  R.draw(R.models.mappointer, M4.trs((p.x - mx) * o, .02, -(p.z - mz) * o, (p.h + 90) * D2R, 0, .75), { mode: 7 });
}
// ---- the original's instruments, laid out for 640 x 480 and enlarged to the window (EXE 0x4222D0) ----
async function loadArt() {
  const pic = async u => { const i = new Image(); i.src = u; await i.decode(); return i; }, names = { icon: 'PU_Health', meter: 'HealthMeter', raft: 'liferaft', flag: 'Flag', ship: 'ExtraShip' }, a = {};
  await Promise.all(Object.entries(names).map(async ([k, n]) => a[k] = await pic(`/data/sprites/${n}.mgs.png`))); a.info = await J('/data/fonts/Century_Gothic14Bold.mgFont.json'); a.font = await pic('/data/fonts/Century_Gothic14Bold.mgFont.png');
  a.dark = document.createElement('canvas'); a.dark.width = a.font.width; a.dark.height = a.font.height; const g = a.dark.getContext('2d'); g.drawImage(a.font, 0, 0); g.globalCompositeOperation = 'source-in'; g.fillStyle = '#080000'; g.fillRect(0, 0, a.dark.width, a.dark.height); return a;
}
function text(g, t, x, y, align = 0) {
  const f = art.info, [cw, ch] = f.cell, m = [...t].map(c => c.charCodeAt(0) - f.first); x -= m.reduce((s, i) => s + f.metrics[i][0], 0) * align;
  for (const [pic, d] of [[art.dark, 1], [art.font, 0]]) { let q = x; for (const i of m) { g.drawImage(pic, i % 16 * cw, (i >> 4) * ch, cw, ch, q + f.metrics[i][1] + d, y + d, cw, ch); q += f.metrics[i][0]; } }
}
function hud() {
  const p = sim.player, cv = $('hud'), [w, h] = R.size, s = h / 480, W = w / s, g = cv.getContext('2d'); if (cv.width !== w || cv.height !== h) { cv.width = w; cv.height = h; }
  g.setTransform(s, 0, 0, s, 0, 0); g.clearRect(0, 0, W, 480); g.imageSmoothingQuality = 'high';
  g.drawImage(art.icon, 10, 5); g.drawImage(art.meter, 0, 0, 110, 18, 32, 8, 110, 18);
  const bar = (n, a, b) => { const r = g.createLinearGradient(0, 11, 0, 23); r.addColorStop(0, a); r.addColorStop(.5, b); r.addColorStop(1, a); g.fillStyle = r; g.fillRect(37, 11, n, 12); }; bar(100, '#5e0008', '#a80f1c'); bar(clamp(Math.ceil(p.hp / p.maxHp * 100), 0, 100), '#2b5c04', '#58a010');
  text(g, String(Math.max(0, Math.round(sim.score))).padStart(9, '0'), W / 2, 2, .5);
  [[art.raft, 30, 36, sim.aboard], [art.flag, 57, 63, sim.rescued], [art.ship, 91, 89, Math.max(0, sim.lives)]].forEach(([i, y, ty, n]) => { g.drawImage(i, W - 30 - i.width, y); text(g, 'x ' + n, W - 28, ty); });
  const now = performance.now(); msg = msg.filter(m => m.until > now); $('msg').textContent = msg.length ? msg[msg.length - 1].t : '';
}

// ---- input: the original's default keys ----
const FK = { KeyW: 0, KeyD: 1, KeyS: 2, KeyA: 3 };
addEventListener('keydown', e => {
  if (!started) return; if (['ArrowUp', 'ArrowDown', 'ArrowLeft', 'ArrowRight', 'Space'].includes(e.code)) e.preventDefault(); if (e.ctrlKey || e.metaKey || e.altKey) return;
  const p = sim.player; if (!AC) AC = new AudioContext(); keys[e.code] = true;
  if (!$('brief').hidden) { if (['Enter', 'Space'].includes(e.code)) closeBrief(); return; }
  if (!e.repeat && (e.code === 'ArrowUp' || e.code === 'ArrowDown')) { held = 0; throttle(e.code === 'ArrowUp' ? 1 : -1, e.shiftKey); }
  if (e.code === 'KeyM' && !e.repeat) mapBig = !mapBig; if (e.code === 'Escape' && !e.repeat) { paused = !paused; $('pause').hidden = !paused; }
  if (e.code === 'NumpadAdd' || e.key === '+' || e.key === '=') zoom = Math.max(0, zoom - .06); if (e.code === 'NumpadSubtract' || e.key === '-') zoom = Math.min(1, zoom + .06);
  if (e.code === 'KeyF' && !e.repeat) document.fullscreenElement ? document.exitFullscreen() : document.documentElement.requestFullscreen();
});
addEventListener('keyup', e => keys[e.code] = false); addEventListener('blur', () => { keys = {}; });
function closeBrief() { $('brief').hidden = true; paused = false; }
// The original repeats the throttle action for as long as the key is down (EXE 0x446CA0, 0x438500, 0x438560). GUESS: one step per 100 ms.
let held = 0;
function throttle(d, shift) { const p = sim.player; if (shift) p.want = d > 0 ? p.maxSpeed + sim.speedUp : 0; else p.want = clamp(p.want + d * p.accel, -p.maxSpeed / REVERSE, p.maxSpeed + sim.speedUp); }
function readKeys(dt) {
  const d = (keys.ArrowUp ? 1 : 0) - (keys.ArrowDown ? 1 : 0), shift = keys.ShiftLeft || keys.ShiftRight; if (d && !shift) { held += dt; while (held >= 100) { held -= 100; throttle(d); } } else held = 0;
  sim.input.turn = (keys.ArrowLeft ? 1 : 0) - (keys.ArrowRight ? 1 : 0); for (const k in FK) sim.input.fire[FK[k]] = +!!keys[k]; }
const tick = dt => { if (bot) bot.step(dt); else readKeys(dt); sim.step(dt); for (const f of fx) f.t += dt; fx = fx.filter(f => f.t < f.life); wakeStep(dt); };

async function boot() {
  R = new Renderer($('view'), TEST); const [ms, tp, tune, text] = await Promise.all([J(`/data/missions/${MSN}.json`), J('/data/missions/templates.json'), fetch(`/data/tuning/${MSN}.ini`).then(r => r.ok ? r : fetch('/data/tuning/msn00-00.ini')).then(r => r.text()), J(`/data/missions/text.json`)]);
  T = ini(tune); $('briefText').textContent = (text[MSN.slice(0, 5)] || []).join('\n').trim(); L = look(ms.prefix); zoom = Q.has('zoom') ? +Q.get('zoom') : .8;  // 0 near, 1 far (EXE 0x423215)
  const need = new Set(['Fireball', 'Splash3', 'Missile', 'shark', 'LifeRaft', 'SkyBackdrop', 'AdditiveSky', 'Gate1WallLeft', 'Gate1WallRight', 'caustic1', 'caustic2', 'Churn', 'Wake1', 'BlackSmoke', 'Frame', 'MapPointer', 'FredonianFlag', 'EnemyFlag', MSN]);
  for (const o of ms.objects) for (const k of [o.model, o.wreck]) if (k) need.add(strip(k)); const tn = ms.tiles.map(t => `${ms.prefix}-${strip(t.name)}`); tn.forEach(n => need.add(n));
  let done = 0; await Promise.all([...need].map(n => R.load(n).then(() => $('load').textContent = `Loading ${++done} of ${need.size}`, e => console.warn(e.message))));  // the game itself refers to a few models it does not have
  mapPic = R.models[MSN.toLowerCase()]; art = await loadArt();
  const height = buildTerrain(ms, tn.map(n => R.models[n.toLowerCase()]));
  const radius = m => { const q = m && R.models[strip(m).toLowerCase()]; return q ? Math.min(6, Math.max(q.hi[0] - q.lo[0], q.hi[2] - q.lo[2]) / 2) : 0; };
  const box = m => { const q = m && R.models[strip(m).toLowerCase()]; return q ? { cx: (q.hi[0] + q.lo[0]) / 2, cz: -(q.hi[2] + q.lo[2]) / 2, hx: (q.hi[0] - q.lo[0]) / 2, hz: (q.hi[2] - q.lo[2]) / 2 } : { cx: 0, cz: 0, hx: 0, hz: 0 }; };
  sim = new Sim(ms, tp, height, radius, box, onEvent, +(Q.get('seed') || 1)); if (Q.has('bot')) bot = new Bot(sim); cam = {};
  if (TEST) return test(); $('loading').hidden = true; started = true; let last = performance.now(), acc = 0;
  const loop = now => { if (!R.canvas.isConnected) return; let d = Math.min(100, now - last); last = now; if (!paused) { acc += d; while (acc >= 16) { tick(16); acc -= 16; } } frame(now); requestAnimationFrame(loop); }; requestAnimationFrame(loop);
  if (Q.has('live')) setTimeout(() => { const b = !$('brief').hidden; $('briefOk').click(); const t = sim.time; setTimeout(async () => { const ms = sim.time - t, closed = $('brief').hidden; frame(performance.now()); const im = new Image(); im.src = R.canvas.toDataURL(); await im.decode(); im.id = 'view'; R.canvas.replaceWith(im); report({ live: true, briefShown: b, briefClosed: closed, advancedMs: ms, glError: R.gl.getError() }); }, 2000); }, 1500);
}
// ?test: run without waiting for the clock, draw one picture, and report to play.py
async function test() {
  const until = +(Q.get('until') || 60) * 1000, t0 = performance.now(); let minHp = 1e9, off = 0; const seq = [];
  if (Q.has('keys')) {            // real key events through the real handlers
    started = true; const key = (t, code, o = {}) => dispatchEvent(new KeyboardEvent(t, { code, key: code, ...o })), run = ms => { for (let i = 0; i < ms; i += 16) tick(16); }, note = n => seq.push([n, +sim.player.x.toFixed(2), +sim.player.z.toFixed(2), +sim.player.h.toFixed(1), sim.player.want, sim.shots.length]);
    note('start'); key('keydown', 'ArrowUp', { shiftKey: true }); run(1000); note('full ahead'); key('keydown', 'ArrowLeft'); run(300); key('keyup', 'ArrowLeft'); note('left'); key('keydown', 'ArrowRight'); run(300); key('keyup', 'ArrowRight'); note('right');
    for (const k of ['KeyW', 'KeyA', 'KeyS', 'KeyD']) { key('keydown', k); run(32); note(k); key('keyup', k); run(900); } key('keydown', 'ArrowDown', { shiftKey: true }); run(1500); note('all stop'); key('keydown', 'KeyM'); seq.push(['map', mapBig]); key('keyup', 'KeyM'); key('keydown', 'Escape'); seq.push(['paused', paused, $('pause').hidden]);
  }
  if (Q.has('check')) {           // each rule on its own, with the ship parked where it matters
    const p = sim.player, R1 = v => +v.toFixed(1), park = (x, z, h) => Object.assign(p, { x, z, h, speed: 0, want: 0, hp: p.maxHp }), run = (ms, f) => { for (let i = 0; i < ms; i += 16) { tick(16); if (f) f(); } }, key = (t, code) => dispatchEvent(new KeyboardEvent(t, { code, key: code }));
    started = true; run(200); const port = sim.objs.find(o => o.kind === KIND.PORT && o.cls === SHIP); seq.push(['port treated as crate', isCrate(port)]);
    const names = ['forward', 'right', 'back', 'left']; for (let k = 0; k < 4; k++) { run(1000); park(-3.6, -60, 90); sim.shots = []; sim.firePlayer(k); const a = sim.shots.map(q => ({ q, x: q.x, z: q.z })); run(200); seq.push([names[k], a.length + ' shells', 'angle off bow', [...new Set(a.map(({ q, x, z }) => Math.round(wrap(Math.atan2(q.z - z, q.x - x) / D2R - 90))))].join()]); }
    run(1000); park(-3.6, -60, 90); const t = []; key('keydown', 'ArrowUp'); for (let i = 0; i < 7; i++) { t.push(Math.round(p.want / 100)); run(112); } key('keyup', 'ArrowUp'); const w = p.want; run(500); seq.push(['held throttle % every 0.1 s', t.join(), 'stays after release', p.want === w]);
    p.want = 0; for (const T of sim.objs.filter(o => o.cls === STATIC && o.main && o.main.damage > 0 && !o.hidden && o.kind !== 25 && o.side === 2)) {
      let best = null; for (let a = 0; a < 360; a += 10) { const x = T.x + 6 * Math.cos(a * D2R), z = T.z + 6 * Math.sin(a * D2R); if (sim.height(x, z) < -.4 && (!best || Math.abs(wrap(a - T.aim)) > Math.abs(wrap(best.a - T.aim)))) best = { x, z, a }; } if (!best) continue;
      park(best.x, best.z, 0); sim.shots = []; const from = T.aim; let vol = 0, fan = []; run(2600, () => { const s = sim.shots.filter(q => q.owner === T && !q.seen); if (s.length) { vol = Math.max(vol, s.length); fan = s.map(q => R1(wrap(Math.atan2(q.s, q.c) / D2R - T.h))); s.forEach(q => q.seen = 1); } p.hp = p.maxHp; });
      seq.push([strip(T.model) + '#' + T.id, 'volley ' + vol, T.kind === 1 ? 'fan ' + fan.join() : `turned ${R1(wrap(T.aim - from))}, error ${R1(wrap(T.aim - best.a))}`]); }
    const sw = sim.objs.find(o => o.kind === KIND.SWITCH), g = sim.objs.filter(o => o.kind === KIND.GATE && o.group === sw.group), st = () => [sw.on ? 'green' : 'red', g.map(q => q.opening ? 'open' : 'shut').join()];
    park(-3.6, -60, 90); run(500); seq.push(['switch away', ...st()]); park(sw.x + 2, sw.z, 0); run(500); seq.push(['switch touched', ...st()]); sim.shots = []; fx = [];
  }
  if (Q.has('whirl')) {           // sail into the whirlpool, then stop so many ms later
    const w = sim.objs.find(o => o.kind === 20), p = sim.player; started = true; w.hidden = false; Object.assign(p, { x: w.x - 2.4, z: w.z, h: 60, speed: 0, want: 0 });
    for (let i = 0; i < 3000 && !w.whirlAt; i += 16) { tick(16); }
    seq.push(['entered', !!w.whirlAt]); if (!w.whirlAt) { w.whirlAt = sim.time; sim.state = 'leaving'; }
    const hp = p.hp; for (let i = 0; i < +Q.get('whirl'); i += 16) { tick(16); if (i % 400 < 16) { const q = sinking(p); seq.push([i, +Math.hypot(q.x - w.x, q.z - w.z).toFixed(2), Math.round(q.turn), +q.size.toFixed(2)]); } } seq.push(['state', sim.state, 'damage while sinking', hp - p.hp]);
  }
  if (Q.has('sharks')) {          // sink the prison from afar and time what happens to its rafts
    const w = sim.objs.find(o => o.kind === KIND.PRISON), stop = +Q.get('sharks') * 1000; w.hidden = false; const T0 = {}, on = sim.emit; sim.emit = (e, o) => { if (['released', 'shark', 'sharkBite', 'raftLost'].includes(e)) { T0[o.id] = T0[o.id] || {}; T0[o.id][e] = T0[o.id][e] || +(sim.time / 1000).toFixed(1); } on(e, o); };
    sim.hurt(w, 1e9); for (let i = 0; i < stop; i += 16) { tick(16); sim.player.hp = sim.player.maxHp; } for (const t of Object.values(T0)) seq.push(['raft freed at ' + t.released, 'sharks after', +(t.shark - t.released).toFixed(1), 'first bite', +(t.sharkBite - t.released).toFixed(1), 'lost after', +(t.raftLost - t.released).toFixed(1)]);
    const q = sim.objs.filter(o => o.script === 'lifeboat').pop(); if (q) Object.assign(sim.player, { x: q.x - 5, z: q.z, h: 0 });
  }
  if (Q.has('die')) for (let i = 0; i < 3; i++) { sim.hurt(sim.player, 1e9); seq.push(['died', sim.lives, sim.state]); for (let k = 0; k < 400; k++) tick(16); seq.push(['then', sim.player.alive, sim.state]); }
  while (sim.time < until && !['won', 'lost'].includes(sim.state)) { tick(16); minHp = Math.min(minHp, sim.player.hp); if (sim.height(sim.player.x, sim.player.z) > 0) off++; }
  const goto = Q.get('at'); if (goto) { const [x, z, h] = goto.split(',').map(Number); Object.assign(sim.player, { x, z, h, speed: 0, want: 0 }); fx = []; wakes = []; for (let i = 0; i < +(Q.get('then') || 0); i += 16) { if (Q.has('sail')) { bot = null; sim.player.want = sim.player.maxSpeed; keys.ArrowLeft = Q.get('sail') === 'left'; } tick(16); sim.player.hp = sim.player.maxHp; } if (Q.has('boom')) onEvent('explode', { x, y: 0, z: z + 4 }); if (Q.has('boom')) for (const f of fx) f.t = 450; }
  $('loading').hidden = true; if (Q.has('big')) mapBig = true; const f0 = performance.now(); for (let i = 0; i < 40; i++) frame(5000); const px = new Uint8Array(4); R.gl.readPixels(0, 0, 1, 1, R.gl.RGBA, R.gl.UNSIGNED_BYTE, px);
  const im = new Image(); im.src = R.canvas.toDataURL(); await im.decode(); im.id = 'view'; R.canvas.replaceWith(im);
  await report({ state: sim.state, time: sim.time / 1000, rescued: sim.rescued, aboard: sim.aboard, lives: sim.lives, score: sim.score, minHp, landSteps: off, pos: [sim.player.x, sim.player.z, sim.player.h].map(v => +v.toFixed(1)), simMs: Math.round(performance.now() - t0), frameMs: (performance.now() - f0) / 40, calls: R.calls, glError: R.gl.getError(), seq, counts, unknown: [...Sim.unknown], log: bot && bot.log, size: [R.canvas.width, R.canvas.height] });
}
const report = o => fetch('/report', { method: 'POST', body: JSON.stringify(o) });
boot().catch(e => { console.error(e); $('load').textContent = 'Could not start: ' + e.message; if (TEST) report({ error: String(e.stack || e) }); });
$('briefOk').onclick = () => { AC = AC || new AudioContext(); closeBrief(); }; $('again').onclick = () => location.reload(); $('resume').onclick = () => { paused = false; $('pause').hidden = true; };
