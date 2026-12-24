// Game rules. World is the original's: +X east, +Z north, angles in degrees
// anticlockwise from +X. No drawing here, so it can run without a screen.
// "EXE" marks behaviour read from the original program, "GUESS" marks invention.
'use strict';
const HOUR = 3.6e6;                       // speeds are per hour, dt is in ms (EXE 0x425508)
const D2R = Math.PI / 180, WPT = 0, SHIP = 1, STATIC = 2, TRIG = 3;
const clamp = (v, a, b) => v < a ? a : v > b ? b : v;
const wrap = a => { a = (a + 180) % 360; return (a < 0 ? a + 360 : a) - 180; };
const dist = (a, b) => Math.hypot(a.x - b.x, a.z - b.z);
const FIRE_ANGLE = [0, -70, 180, 70];     // forward, right, back, left (EXE 0x432CEA)
const REVERSE = 1.75;                     // EXE 0x47BFE4: reverse is top speed / 1.75
const RESCUE = { radius: 6, rate: 250, value: 5000 };           // TDmsn00-00.ini
const GUN = { range: [6, 8, 6, 8], rate: 500, speed: 50000 };    // ShipData.ini
// The player's eight turrets: forward, left offset (from the model), directions they can fire in, damage, rest direction (EXE 0x430F50)
const MOUNTS = [[1.63, -.02, [0, 1, 3], 1000, 0], [-.22, -.02, [1, 2, 3], 1000, 2], [1.04, -.02, [0, 1, 3], 1000, 0], [-.82, -.02, [1, 2, 3], 1000, 2],
  [.17, -.31, [1], 500, 1], [.77, -.31, [1], 500, 1], [.77, .27, [3], 500, 3], [.17, .27, [3], 500, 3]];
const TURN = 324000;                      // turret degrees per hour, 90 a second (EXE 0x4096B0)
const RANGING = { steps: [4, 6, 8, 10], fan: [-10, 0, 10] };    // RangeTurretRange1-4 in the tuning file; EXE 0x409150
const KIND = { TRANSPORT: 5, GATE: 8, RAFT: 9, PORT: 15, PRISON: 19, SWITCH: 21 };
const CRATE = { 11: 'life', 12: 'health', 29: 'half', 15: 'speed' };
const RAFTS = { 5: 2, 19: 5 };            // EXE 0x4321E2
const isCrate = o => o.cls === STATIC && o.kind in CRATE;       // ships reuse the same numbers: a port is ship kind 15

class Sim {
  constructor(mission, templates, height, radiusOf, boxOf, emit = () => {}, seed = 1) {
    Object.assign(this, { mission, templates, height, radiusOf, boxOf, emit, seed, time: 0, shots: [], rescued: 0, aboard: 0,
      score: 0, lives: 3, state: 'play', input: { turn: 0, throttle: 0, fire: [0, 0, 0, 0] }, nextId: 1000, brief: false, speedUp: 0 });
    this.objs = mission.objects.map(o => this.make(o));
    this.player = this.objs.find(o => o.side === 1 && o.kind === 1);
  }
  rnd() { this.seed = (this.seed * 48271) % 2147483647; return this.seed / 2147483647; }
  make(o) {
    const m = o.motion || [], f = o.flags || 0;
    const e = { ...o, x: o.pos[0], y: o.pos[1], z: o.pos[2], h: o.heading || 0, hp: o.health || 0, maxHp: o.health || 0, born: this.time,
      alive: true, hidden: !!(f & 0x80), speed: 0, want: 0, rudder: 0, aim: o.heading || 0, step: 0, accel: m[0], turnRate: m[1], maxSpeed: m[3], lastFire: MOUNTS.map(() => -1e9), dirs: MOUNTS.map(m => m[4]), box: this.boxOf(o.model),
      script: o.script && o.script.toLowerCase(), f: {}, r: this.radiusOf(o.model), open: 0, opening: false, on: false, roll: 0 };
    if (f & 4) e.y = 3; else if (f & 0x10) e.y = 0; else if (f & 0x20) e.y = Math.max(this.height(e.x, e.z), 0);   // EXE 0x43D07F
    e.moves = e.cls === SHIP && e.turnRate > 1000 && e.maxSpeed > 1 && e.kind !== KIND.RAFT && e.kind !== KIND.SWITCH;
    return e;
  }
  spawnType(cls, type, x, z) {
    const e = this.make({ ...this.templates[cls][type], cls, type, group: -1, id: this.nextId++, pos: [x, 0, z] }); this.objs.push(e); return e;
  }
  group(g) { return this.objs.filter(o => o.group === g); }

  // ---- movement ----
  shut(g) { return g.kind === KIND.GATE && g.alive && g.open < .6; }
  overlap(e, x, z, h) {                    // 0 = free; larger = deeper in something solid
    const c = Math.cos(h * D2R), s = Math.sin(h * D2R), L = e.r; let p = 0;
    for (const [a, b] of [[L, 0], [L * .5, .3], [L * .5, -.3], [0, .35], [0, -.35], [-L * .6, .3], [-L * .6, -.3]]) {
      const px = x + c * a - s * b, pz = z + s * a + c * b; p += Math.max(0, this.height(px, pz) + .25);
      for (const g of this.solid) if (g !== e) {
        if (g.kind === KIND.GATE) { if (this.shut(g)) p += Math.max(0, .45 - this.gateDist(g, px, pz)); }
        else p += Math.max(0, g.r * .75 - Math.hypot(px - g.x, pz - g.z));
      }
    }
    return p;
  }
  gateDist(g, x, z) {
    const c = Math.cos(g.h * D2R), s = Math.sin(g.h * D2R), dx = x - g.x, dz = z - g.z;
    return Math.hypot(Math.max(0, Math.abs(dx * c + dz * s) - 2.05), -dx * s + dz * c);
  }
  move(e, dt) {
    const H = dt / HOUR, max = e.maxSpeed + (e === this.player ? this.speedUp : 0), step = e.accel * dt / 100;  // GUESS: 100 ms per step
    e.speed += clamp(clamp(e.want, -max / REVERSE, max) - e.speed, -step, step);
    e.rudder += clamp(e.turn - e.rudder, -20000 * H, 20000 * H);                       // EXE 0x4255A8
    const w = e.turnRate * e.rudder * Math.min(1, Math.abs(e.speed) / (max / 2));     // EXE 0x425540
    const nh = wrap(e.h + w * H), d = e.speed * H, was = this.overlap(e, e.x, e.z, e.h);
    if (this.overlap(e, e.x, e.z, nh) <= was + 1e-6) e.h = nh;
    const dx = Math.cos(e.h * D2R) * d, dz = Math.sin(e.h * D2R) * d; let ok = false;
    for (const [a, b] of [[dx, dz], [dx, 0], [0, dz]]) if ((a || b) && this.overlap(e, e.x + a, e.z + b, e.h) <= was + 1e-6) { e.x += a; e.z += b; ok = true; break; }
    if (!ok && Math.abs(e.speed) > 3000) { if (e === this.player) this.emit('aground', e); e.speed *= .3; }
    e.roll += (-15 * (e.speed * w) / (max * e.turnRate) - e.roll) * Math.min(1, dt / 200);  // EXE 0x425699
  }
  steer(e, x, z, dt) {                     // EXE 0x402590: rudder = error / 20 degrees
    const err = wrap(Math.atan2(z - e.z, x - e.x) / D2R - e.h); e.turn = clamp(err * .05, -1, 1);
    e.want = e.maxSpeed * (Math.abs(err) > 100 ? .25 : Math.abs(err) > 40 ? .5 : 1);
  }

  // ---- route finding (GUESS: the original steers by hand-placed attractor points) ----
  blockedCell(i, j) {
    const x = i - 127.5, z = j - 127.5;
    for (const [a, b] of [[0, 0], [.9, 0], [-.9, 0], [0, .9], [0, -.9]]) if (this.height(x + a, z + b) > -.3) return true;
    for (const g of this.solid) if (g.kind === KIND.GATE ? this.shut(g) && this.gateDist(g, x, z) < 1.1 : Math.hypot(x - g.x, z - g.z) < g.r + .8 && g.kind === KIND.PRISON) return true;
    return false;
  }
  grid() {
    const key = this.solid.map(g => g.id + (g.kind === KIND.GATE && this.shut(g) ? 's' : 'o')).join();
    if (key !== this.gridKey) { this.gridKey = key; this.cells = new Uint8Array(65536); for (let j = 0; j < 256; j++) for (let i = 0; i < 256; i++) this.cells[j * 256 + i] = +this.blockedCell(i, j); }
    return this.cells;
  }
  wet(a, b) { for (let k = 1; k < 9; k++) { const x = a.x + (b.x - a.x) * k / 8, z = a.z + (b.z - a.z) * k / 8; if (this.height(x, z) > -.1 || this.solid.some(g => this.shut(g) && this.gateDist(g, x, z) < .3)) return false; } return true; }
  route(a, b, reach = 1.5) {               // A*; returns points or null
    const G = this.grid(), I = v => clamp(Math.floor(v + 128), 0, 255); let s = I(a.z) * 256 + I(a.x), best = 1e9;
    if (G[s]) { let q = s; for (let j = -3; j < 4; j++) for (let i = -3; i < 4; i++) { const n = s + j * 256 + i; if (n >= 0 && n < 65536 && !G[n] && i * i + j * j < best && this.wet(a, { x: (n & 255) - 127.5, z: (n >> 8) - 127.5 })) { best = i * i + j * j; q = n; } } s = q; }
    const g = new Float32Array(65536).fill(1e9), from = new Int32Array(65536).fill(-1), gx = b.x + 127.5, gz = b.z + 127.5, H = [];
    const h = n => Math.hypot((n & 255) - gx, (n >> 8) - gz);
    const push = (n, f) => { let i = H.push([f, n]) - 1; while (i) { const p = i - 1 >> 1; if (H[p][0] <= f) break; H[i] = H[p]; i = p; } H[i] = [f, n]; };
    const pop = () => { const t = H[0], l = H.pop(); if (H.length) { let i = 0; for (;;) { let c = 2 * i + 1; if (c >= H.length) break; if (c + 1 < H.length && H[c + 1][0] < H[c][0]) c++; if (H[c][0] >= l[0]) break; H[i] = H[c]; i = c; } H[i] = l; } return t; };
    g[s] = 0; push(s, h(s));
    while (H.length) {
      const [f, n] = pop(); if (f > g[n] + h(n) + 1e-3) continue;
      if (h(n) <= reach) { const P = []; for (let k = n; k >= 0; k = from[k]) P.push({ x: (k & 255) - 127.5, z: (k >> 8) - 127.5 }); return P.reverse(); }
      const x = n & 255, y = n >> 8;
      for (let j = -1; j < 2; j++) for (let i = -1; i < 2; i++) {
        const X = x + i, Y = y + j; if ((!i && !j) || X < 0 || Y < 0 || X > 255 || Y > 255) continue;
        const m = Y * 256 + X; if (G[m] || (i && j && (G[y * 256 + X] || G[Y * 256 + x]))) continue;
        const c = g[n] + (i && j ? 1.414 : 1); if (c < g[m] - 1e-4) { g[m] = c; from[m] = n; push(m, c + h(m)); }
      }
    }
    return null;
  }
  clear(a, b) { const G = this.grid(), n = Math.ceil(dist(a, b) * 2); for (let k = 0; k <= n; k++) { const x = a.x + (b.x - a.x) * k / n, z = a.z + (b.z - a.z) * k / n; if (G[clamp(Math.floor(z + 128), 0, 255) * 256 + clamp(Math.floor(x + 128), 0, 255)]) return false; } return true; }
  goTo(e, t, dt, reach = 1.5) {            // true if a way exists
    if (!e.path || this.time > e.pathAt || e.pathGrid !== this.gridKey) { e.path = this.route(e, t, reach); e.pathAt = this.time + 1500; e.pathGrid = this.gridKey; }
    if (!e.path) { e.want = 0; e.turn = 0; return false; }
    while (e.path.length > 1 && dist(e, e.path[0]) < 1.2) e.path.shift();
    let k = 0; for (let i = Math.min(12, e.path.length - 1); i > 0; i--) if (this.clear(e, e.path[i])) { k = i; break; }
    this.steer(e, e.path[k].x, e.path[k].z, dt);
    if (this.time > (e.stuckAt || 0)) { if (e.lastPos && dist(e, e.lastPos) < .3) e.backOff = this.time + 1600; e.lastPos = { x: e.x, z: e.z }; e.stuckAt = this.time + 2600; }
    if (this.time < e.backOff) e.want = -e.maxSpeed / 2;
    return true;
  }

  // ---- weapons: shells fly straight and hit whatever they meet (EXE 0x432BF0, 0x431BD0, 0x4323C0) ----
  shoot(e, x0, z0, angle, range, damage, speed, arc = 0) {
    const c = Math.cos(angle * D2R), s = Math.sin(angle * D2R), y1 = Math.max(0, this.height(x0 + c * range, z0 + s * range));
    this.shots.push({ x0, z0, y0: e.y + .5, y1, x: x0, z: z0, c, s, d: 0, range, speed: speed / HOUR, arc, damage, side: e.side, owner: e });
  }
  firePlayer(k) {                          // no aiming help: every turret that can point this way fires at a fixed angle
    const p = this.player, c = Math.cos(p.h * D2R), s = Math.sin(p.h * D2R); let n = 0; if (!p.alive) return;
    MOUNTS.forEach(([f, l, dirs, damage], i) => {
      if (!dirs.includes(k) || this.time - p.lastFire[i] < GUN.rate) return; p.lastFire[i] = this.time; p.dirs[i] = k; n++;
      this.shoot(p, p.x + c * f - s * l, p.z + s * f + c * l, p.h + FIRE_ANGLE[k], GUN.range[k], damage, GUN.speed);
    });
    if (n) this.emit('gunPlayer', p);
  }
  hittable(o, by) { return o.alive && !o.hidden && o.maxHp > 0 && !(o.flags & 1) && (o.cls === SHIP || o.cls === STATIC) && o.side !== by && o.side < 3 && !isCrate(o) && ![KIND.RAFT, KIND.SWITCH, KIND.GATE, 20].includes(o.kind); }
  blocks(o, side) {                        // flag 1 = cannot be damaged, but still stops shells
    if (!o.alive || o.hidden || !o.model || o.kind === 20) return false; if (o.cls === SHIP && o.kind === KIND.GATE) return this.shut(o);
    return o.side !== side && (o.cls === SHIP || o.cls === STATIC && side === 1 && !isCrate(o) && o.maxHp > 0);
  }
  inBox(o, x, z) { const c = Math.cos(o.h * D2R), s = Math.sin(o.h * D2R), dx = x - o.x, dz = z - o.z, b = o.box; return Math.abs(dx * c + dz * s - b.cx) < b.hx && Math.abs(-dx * s + dz * c - b.cz) < b.hz; }
  lead(e, t, speed) { const k = dist(e, t) / speed; return Math.atan2(t.z + Math.sin(t.h * D2R) * t.speed * k - e.z, t.x + Math.cos(t.h * D2R) * t.speed * k - e.x) / D2R; }
  swing(e, a, dt) { const d = wrap(a - e.aim), m = TURN * dt / HOUR; e.aim = Math.abs(d) <= m ? a : e.aim + Math.sign(d) * m; return Math.abs(wrap(a - e.aim)); }
  fireAt(e, w, t) {                        // guns are already swinging; fire once they point within 5 degrees (EXE 0x4095F4)
    if (!w || w.damage <= 0 || w.velocity < 1000 || !t.alive || this.time - e.lastFire[0] < w.reload || dist(e, t) >= Math.max(w.sideRange, w.frontRange)) return false;
    const a = this.lead(e, t, w.velocity); if (Math.abs(wrap(a - e.aim)) >= 5) return false;
    const d = dist(e, t); e.lastFire[0] = this.time; this.shoot(e, e.x, e.z, e.aim, d, w.damage, w.velocity, d * .01); this.emit('gunEnemy', e); return true;
  }
  guns(o, p, dt) {
    const w = o.main, R = o.radii || [20, 20], d = dist(o, p); if (!w || w.damage <= 0 || w.velocity < 1000) return;
    if (o.cls === STATIC && o.kind === 1) {                                            // the three-barrelled ranging turret: a fan, each volley further out
      if (p.alive && d < (o.awake ? R[0] : R[1])) o.awake = true; else { o.awake = false; return; }
      if (this.time - o.lastFire[0] < w.reload) return; o.lastFire[0] = this.time;
      for (const a of RANGING.fan) this.shoot(o, o.x, o.z, o.h + a, RANGING.steps[o.step], w.damage, w.velocity, RANGING.steps[o.step] * .01);
      o.step = (o.step + 1) % 4; this.emit('gunEnemy', o); return;
    }
    if (p.alive && d < R[0]) { this.swing(o, this.lead(o, p, w.velocity), dt); if (o.cls === STATIC) this.fireAt(o, w, p); }
    else if (o.cls === SHIP) this.swing(o, o.h, dt);
  }
  hurt(o, n) {
    if (o === this.player && this.time < (o.safeUntil || 0)) return;
    o.hp -= n; if (o.hp > 0 || !o.alive) return;
    o.alive = false; o.diedAt = this.time; this.emit('explode', o);
    if (o === this.player) { this.lives--; this.emit('playerDied', o); return; }
    this.score += Math.round(o.maxHp / 10);                                            // GUESS
    if (RAFTS[o.kind]) this.release = [...(this.release || []), { o, n: RAFTS[o.kind], at: this.time + 800 }];
  }
  updateShots(dt) {
    for (const q of this.shots) {
      const step = q.speed * dt, n = Math.ceil(step / .15);
      for (let k = 0; k < n && !q.done; k++) {
        q.d = Math.min(q.range, q.d + step / n); q.x = q.x0 + q.c * q.d; q.z = q.z0 + q.s * q.d; const f = q.d / q.range; q.y = q.y0 + (q.y1 - q.y0) * f + 4 * q.arc * f * (1 - f);
        const o = this.objs.find(o => o !== q.owner && this.blocks(o, q.side) && this.inBox(o, q.x, q.z));
        if (o) { q.done = true; this.emit('hit', { x: q.x, y: q.y, z: q.z }); if (this.hittable(o, q.side)) this.hurt(o, q.damage); }
        else if (q.d >= q.range) { q.done = true; this.emit(this.height(q.x, q.z) < 0 ? 'splash' : 'dust', { x: q.x, y: q.y1, z: q.z }); }
      }
    }
    this.shots = this.shots.filter(q => !q.done);
  }

  // ---- the original mission scripts ----
  run(o, dt) {
    const S = this.mission.scripts[o.script]; if (!S) return;
    const p = this.player, near = r => p.alive && dist(o, p) < r, R = o.area || o.radii || o.size || [0, 0];
    let i = 0;
    for (let n = 0; n < 60 && i >= 0; n++) {
      const [op, a, b, yes, no] = S[i]; let r = true;
      switch (op) {
        case 'START': case 'LABEL': break;
        case 'END': return;
        case 'GOTO': i = S.findIndex(q => q[0] === 'LABEL' && q[1] === a); continue;
        case 'FLAG IF': r = !!o.f[a]; break;
        case 'FLAG SET': o.f[a] = 1; break;
        case 'FLAG CLR': o.f[a] = 0; break;
        case 'MAX RESCUE': r = this.rescued > a; break;                                 // EXE 0x4079F0
        case 'GATE OPEN': case 'GATE CLOSE':
          for (const g of this.group(o.group)) if (g.kind === KIND.GATE && g.opening !== (op === 'GATE OPEN')) { g.opening = !g.opening; this.emit(g.opening ? 'gateOpen' : 'gateClose', g); } break;
        case 'KILL': o.alive = false; o.gone = true; return;
        case 'SEARCH': r = near(o.cls === TRIG ? R[0] : R[1] || R[0]); if (r) o.target = p; break;
        case 'INMYSEARCH': r = near(R[0]); break;
        case 'ENCOUNTER': r = near(R[0]); break;
        case 'INENCOUNTER': r = near(R[1]); break;
        case 'GET PLR': break;
        case 'MSNBRIEF': this.brief = true; this.emit('brief', o); break;
        case 'IDALIVE': r = this.objs.some(q => q.id === a && q.alive); break;
        case 'SHOWGRP': for (const g of this.group(a)) if (g.hidden === !!b) { g.hidden = !b; if (b) this.emit('reveal', g); } break;
        case 'HIDEME': o.hidden = true; break;
        case 'SHOWME': o.hidden = false; break;
        case 'ISSWITCH': r = o.on; break;
        case 'SwitchON': o.on = !!a; this.emit('switch', o); break;
        case 'LIFETIME': r = this.time - (o.whirlAt || o.born) > a; break;
        case 'DOWHIRL': o.whirlAt = this.time; this.state = 'leaving'; this.emit('whirl', o); break;
        case 'NXTCHKPT': this.win(); return;
        case 'GET WPT': o.wpt = this.objs.filter(q => q.cls === WPT).sort((x, y) => dist(x, o) - dist(y, o))[0]; break;
        case 'WPT SLUG': o.wpt = this.group(o.scriptGroup).filter(q => q.cls === WPT).sort((x, y) => x.order - y.order)[0]; break;
        case 'GO WPT': r = false; if (o.wpt) { r = dist(o, o.wpt) < 2; if (!r && !o.goal) o.goal = o.wpt; } break;
        case 'NEXT WPT': if (o.wpt) { const w = this.group(o.wpt.group).filter(q => q.cls === WPT).sort((x, y) => x.order - y.order); o.wpt = w[(w.indexOf(o.wpt) + 1) % w.length]; } break;
        case 'ATTRACT': o.goal = dist(o, p) > 5 ? p : null; if (!o.goal) o.idle = true; break;
        case 'MAIN FIRE': this.fireAt(o, o.main, o.target || p); break;
        case 'SEC FIRE': break;                                                         // depth charges: only useful against submarines
        case 'SHARK': if (!o.shark) { o.shark = this.time; this.emit('shark', o); } break;
        case 'SINK': o.alive = false; o.diedAt = this.time; this.emit('raftLost', o); return;
        default: if (!Sim.unknown.has(op)) { Sim.unknown.add(op); this.emit('unknownOp', op); }
      }
      i = r ? yes : no;
    }
  }
  win() { if (this.state === 'won') return; this.rescued += this.aboard; this.aboard = 0; this.state = 'won'; this.emit('won'); }  // EXE 0x405540

  step(dt) {
    if (this.state === 'won' || this.state === 'lost') return;
    this.time += dt; const p = this.player, I = this.input;
    this.solid = this.objs.filter(o => o.alive && !o.hidden && (o.kind === KIND.GATE || o.kind === KIND.PRISON || o.moves));
    if (p.alive && this.state === 'play') {
      p.want = clamp(p.want, -p.maxSpeed / REVERSE, p.maxSpeed + this.speedUp); p.turn = I.turn; for (let k = 0; k < 4; k++) if (I.fire[k]) this.firePlayer(k);
      this.move(p, dt);
    } else if (this.state === 'play' && this.time - p.diedAt > 3000) {
      if (this.lives <= 0) { this.state = 'lost'; this.emit('lost'); return; }
      Object.assign(p, { alive: true, hp: p.maxHp, speed: 0, want: 0, safeUntil: this.time + 3000 }); this.emit('respawn', p);  // repaired where it sank (EXE 0x4343BE); RespawnInvincibleTime
    }
    const think = Math.floor(this.time / 100) !== Math.floor((this.time - dt) / 100);
    for (const o of this.objs) {
      if (!o.alive || o === p) continue;
      if (think && o.script && (!o.hidden || o.kind === 20)) { o.goal = null; o.idle = false; this.run(o, dt); }
      if (o.hidden) continue;
      if (o.kind === KIND.GATE) o.open = clamp(o.open + (o.opening ? dt : -dt) / 2000, 0, 1);
      if (o.moves && o.script) { o.turn = 0; o.want = 0; if (o.goal) this.goTo(o, o.goal, dt, o.goal === p ? 4 : 1.5); this.move(o, dt); }
      if (this.state === 'play' && o.side === 2 && (o.cls === STATIC || o.moves)) this.guns(o, p, dt);
      if (o.shark && this.time - o.shark > 4600 + 450 * (o.bites || 0)) { o.bites = (o.bites || 0) + 1; this.emit('sharkBite', o); }   // GUESS: exact moments
      if (!p.alive || this.state !== 'play') continue;
      const d = dist(o, p);
      if (o.kind === KIND.RAFT && d < 2 + .5) { o.alive = false; o.gone = true; this.aboard++; this.emit('raft', o); }
      else if (o.kind === KIND.PORT && this.aboard && d < RESCUE.radius && this.time - (o.lastDrop || 0) > RESCUE.rate) {  // EXE 0x403640
        o.lastDrop = this.time; this.aboard--; this.rescued++; this.score += RESCUE.value; this.emit('rescued', o);
      } else if (isCrate(o) && d < 1.8) {
        o.alive = false; o.gone = true; const c = CRATE[o.kind]; this.emit('crate', c);
        if (c === 'life') this.lives++; else if (c === 'speed') this.speedUp = 2500; else p.hp = Math.min(p.maxHp, p.hp + (c === 'half' ? p.maxHp / 2 : p.maxHp));
      }
    }
    for (const q of this.release || []) if (this.time > q.at && q.n > 0) {
      q.at = this.time + 250; q.n--; const n = this.rnd() * 360, r = q.o.r + 1 + this.rnd(); let x = q.o.x, z = q.o.z;
      for (let k = 0; k < 24; k++) { const a = (n + k * 15) * D2R; x = q.o.x + Math.cos(a) * r; z = q.o.z + Math.sin(a) * r; if (this.height(x, z) < -.4 && this.route(p, { x, z }, 1)) break; }
      const b = this.spawnType(SHIP, 216, x, z); b.script = 'lifeboat'; b.h = n;  // lifeboat.gle: sharks after 10 s, lost after 16 s (EXE 0x43FA60)
      this.emit('released', b);
    }
    this.updateShots(dt);
  }
}
Sim.unknown = new Set();

// Autopilot used to prove the mission can be completed (?bot=1).
class Bot {
  constructor(sim) { this.s = sim; this.log = []; }
  step(dt) {
    const s = this.s, p = s.player; if (!p.alive || s.state !== 'play') { s.input.fire = [0, 0, 0, 0]; return; }
    if (!s.solid) return;
    if (!(s.time < this.next)) {
      this.next = s.time + 1000; const A = f => s.objs.filter(o => o.alive && !o.hidden && f(o)).sort((a, b) => dist(a, p) - dist(b, p)), can = o => s.route(p, o, o.reach);
      const reach = (l, r) => { for (const o of l) { if (s.route(p, o, r)) return { o, r }; } return null; };
      const loose = A(o => o.kind === KIND.RAFT), exit = s.objs.find(o => o.kind === 20);
      const hurtful = p.hp < p.maxHp * .5 && reach(A(o => o.cls === STATIC && (o.kind === 29 || o.kind === 12)), 1.2);
      this.goal = hurtful || (loose[0] && dist(loose[0], p) < 14 && reach(loose.filter(o => dist(o, p) < 14), 1.5)) || (s.aboard && reach(A(o => o.kind === KIND.PORT), 5.2)) || (s.rescued >= 5 && s.route(p, exit, 1.5) && { o: exit, r: 1 }) ||
        reach(loose, 1.5) || reach(A(o => o.cls === SHIP && (o.kind === KIND.TRANSPORT || o.kind === KIND.PRISON)), 5) || (!s.group(5).some(g => g.opening) && reach(A(o => o.kind === KIND.SWITCH), 3)) || reach(A(o => o.moves && o.side === 2), 6);
      const n = this.goal ? (this.goal.o.model || '?') + '#' + this.goal.o.id : 'none'; if (n !== this.was) { this.was = n; this.log.push(`${(s.time / 1000).toFixed(0)}s ${n} @${p.x.toFixed(0)},${p.z.toFixed(0)} r${s.rescued}+${s.aboard}`); }
    }
    if (this.goal) { s.goTo(p, this.goal.o, dt, this.goal.r); s.input.turn = p.turn; if (dist(p, this.goal.o) < this.goal.r) p.want = 0; } else { s.input.turn = 0; p.want = 0; }
    if (this.goal && s.hittable(this.goal.o, 1) && dist(p, this.goal.o) < 7.5) {      // turn until the bow or a broadside bears
      const o = this.goal.o, b = Math.atan2(o.z - p.z, o.x - p.x) / D2R - p.h, e = [0, -70, 70].map(a => wrap(b - a)).sort((x, y) => Math.abs(x) - Math.abs(y))[0], back = Math.floor(s.time / 2500) % 2;
      s.input.turn = clamp(e * .05, -1, 1); p.want = Math.abs(e) < 4 ? 0 : (back ? -1 : 1) * p.maxSpeed * .4;
    }
    if (!(s.time < this.noiseAt)) { this.noiseAt = s.time + 400; this.noise = (s.rnd() - .5) * .5; } s.input.turn = clamp(s.input.turn + this.noise, -1, 1);   // an unsteady hand, different for each seed
    s.input.fire = FIRE_ANGLE.map((a, k) => +s.objs.some(o => s.hittable(o, 1) && dist(o, p) - o.r * .5 < GUN.range[k] + .8 && Math.abs(wrap(Math.atan2(o.z - p.z, o.x - p.x) / D2R - p.h - a)) < 4 + Math.atan2(o.r * .7, dist(o, p)) / D2R));
  }
}
