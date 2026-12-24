// "EXE" marks behaviour read from the original program, "GUESS" marks invention.
#include "sim.h"
#include <SDL3/SDL_stdinc.h>

static constexpr double HOUR = 3.6e6;                   // speeds are per hour, dt is in ms (EXE 0x425508)
static constexpr double GUN_RATE = 500, GUN_SPEED = 50000;                       // ShipData.ini
static constexpr double RESCUE_RADIUS = 6, RESCUE_RATE = 250;                    // TDmsn00-00.ini
static constexpr int RESCUE_VALUE = 5000;
static constexpr double TURN = 324000;                  // turret degrees per hour, 90 a second (EXE 0x4096B0)
static constexpr double RANGING_STEPS[4] = {4, 6, 8, 10}, RANGING_FAN[3] = {-10, 0, 10};  // RangeTurretRange1-4 in the tuning file; EXE 0x409150

// The player's eight turrets: forward, left offset (from the model), directions they can fire in, damage, rest direction (EXE 0x430F50)
struct Mount { double f, l; bool dirs[4]; double damage; int rest; };
static constexpr Mount MOUNTS[MOUNT_COUNT] = {
    {1.63, -.02, {1, 1, 0, 1}, 1000, 0}, {-.22, -.02, {0, 1, 1, 1}, 1000, 2}, {1.04, -.02, {1, 1, 0, 1}, 1000, 0}, {-.82, -.02, {0, 1, 1, 1}, 1000, 2},
    {.17, -.31, {0, 1, 0, 0}, 500, 1}, {.77, -.31, {0, 1, 0, 0}, 500, 1}, {.77, .27, {0, 0, 0, 1}, 500, 3}, {.17, .27, {0, 0, 0, 1}, 500, 3}};

bool isCrate(const Obj& o) { return o.cls == STATIC && (o.kind == 11 || o.kind == 12 || o.kind == 29 || o.kind == 15); }  // ships reuse the same numbers: a port is ship kind 15
static int raftsIn(int kind) { return kind == Kind::TRANSPORT ? 2 : kind == Kind::PRISON ? 5 : 0; }   // EXE 0x4321E2

Sim::Sim(SimSetup setup, int seed) : S(std::move(setup)), seed_(seed) {
    for (auto& o : S.mission.objects) objs.push_back(make(o));
    for (Obj& o : objs) if (!player && o.side == 1 && o.kind == 1) player = &o;
    need(player, "the mission has no player ship");
}
double Sim::rnd() { seed_ = seed_ * 48271 % 2147483647; return double(seed_) / 2147483647; }
void Sim::emit(const char* n, Obj* o) { Event e{n, o}; if (o) { e.hasPos = true; e.x = o->x; e.y = o->y; e.z = o->z; } S.emit(e); }
void Sim::emitAt(const char* n, double x, double y, double z) { S.emit(Event{n, nullptr, true, x, y, z}); }

Obj Sim::make(const ObjectData& o) {
    Obj e;
    static_cast<ObjectData&>(e) = o;
    e.x = o.pos[0]; e.y = o.pos[1]; e.z = o.pos[2]; e.h = e.aim = o.heading; e.hp = e.maxHp = o.health; e.born = time;
    e.hidden = o.flags & 0x80;
    for (int i = 0; i < MOUNT_COUNT; i++) { e.lastFire[i] = -1e9; e.dirs[i] = MOUNTS[i].rest; }
    e.box = S.boxOf(o.model); e.r = S.radiusOf(o.model);
    if (o.flags & 4) e.y = 3; else if (o.flags & 0x10) e.y = 0; else if (o.flags & 0x20) e.y = std::max(height(e.x, e.z), 0.);   // EXE 0x43D07F
    e.moves = e.cls == SHIP && e.turnRate > 1000 && e.maxSpeed > 1 && e.kind != Kind::RAFT && e.kind != Kind::SWITCH;
    return e;
}
Obj& Sim::spawnType(int cls, int type, double x, double z) {
    auto i = S.templates[cls].find(type);
    ObjectData o = i == S.templates[cls].end() ? ObjectData{} : i->second;
    o.cls = cls; o.type = type; o.group = -1; o.id = nextId_++; o.pos = {x, 0, z};
    objs.push_back(make(o));
    return objs.back();
}
std::vector<Obj*> Sim::group(int g) { std::vector<Obj*> r; for (Obj& o : objs) if (o.group == g) r.push_back(&o); return r; }

// ---- movement ----
double Sim::overlap(const Obj& e, double x, double z, double h) const {     // 0 = free; larger = deeper in something solid
    double c = std::cos(h * D2R), s = std::sin(h * D2R), L = e.r, p = 0;
    const double probe[7][2] = {{L, 0}, {L * .5, .3}, {L * .5, -.3}, {0, .35}, {0, -.35}, {-L * .6, .3}, {-L * .6, -.3}};
    for (auto& [a, b] : probe) {
        double px = x + c * a - s * b, pz = z + s * a + c * b;
        p += std::max(0., height(px, pz) + .25);
        for (const Obj* g : solid) if (g != &e) {
            if (g->kind == Kind::GATE) { if (shut(*g)) p += std::max(0., .45 - gateDist(*g, px, pz)); }
            else p += std::max(0., g->r * .75 - std::hypot(px - g->x, pz - g->z));
        }
    }
    return p;
}
double Sim::gateDist(const Obj& g, double x, double z) const {
    double c = std::cos(g.h * D2R), s = std::sin(g.h * D2R), dx = x - g.x, dz = z - g.z;
    return std::hypot(std::max(0., std::abs(dx * c + dz * s) - 2.05), -dx * s + dz * c);
}
void Sim::move(Obj& e, double dt) {
    double H = dt / HOUR, max = e.maxSpeed + (&e == player ? speedUp : 0), step = e.accel * dt / 100;     // GUESS: 100 ms per step
    e.speed += clampd(clampd(e.want, -max / REVERSE, max) - e.speed, -step, step);
    e.rudder += clampd(e.turn - e.rudder, -20000 * H, 20000 * H);                       // EXE 0x4255A8
    double w = e.turnRate * e.rudder * std::min(1., std::abs(e.speed) / (max / 2));     // EXE 0x425540
    double nh = wrap(e.h + w * H), d = e.speed * H, was = overlap(e, e.x, e.z, e.h);
    if (overlap(e, e.x, e.z, nh) <= was + 1e-6) e.h = nh;
    double dx = std::cos(e.h * D2R) * d, dz = std::sin(e.h * D2R) * d;
    bool ok = false;
    const double tries[3][2] = {{dx, dz}, {dx, 0}, {0, dz}};                            // slide along the shore
    for (auto& [a, b] : tries) if ((a != 0 || b != 0) && overlap(e, e.x + a, e.z + b, e.h) <= was + 1e-6) { e.x += a; e.z += b; ok = true; break; }
    if (!ok && std::abs(e.speed) > 3000) { if (&e == player) emit("aground", &e); e.speed *= .3; }
    e.roll += (-15 * (e.speed * w) / (max * e.turnRate) - e.roll) * std::min(1., dt / 200);  // EXE 0x425699
}
void Sim::steer(Obj& e, Point t) {                      // EXE 0x402590: rudder = error / 20 degrees
    double err = wrap(std::atan2(t.z - e.z, t.x - e.x) / D2R - e.h);
    e.turn = clampd(err * .05, -1, 1);
    e.want = e.maxSpeed * (std::abs(err) > 100 ? .25 : std::abs(err) > 40 ? .5 : 1);
}

// ---- route finding (GUESS: the original steers by hand-placed attractor points) ----
bool Sim::blockedCell(int i, int j) const {
    double x = i - 127.5, z = j - 127.5;
    const double near[5][2] = {{0, 0}, {.9, 0}, {-.9, 0}, {0, .9}, {0, -.9}};
    for (auto& [a, b] : near) if (height(x + a, z + b) > -.3) return true;
    for (const Obj* g : solid) {
        if (g->kind == Kind::GATE) { if (shut(*g) && gateDist(*g, x, z) < 1.1) return true; }
        else if (g->kind == Kind::PRISON && std::hypot(x - g->x, z - g->z) < g->r + .8) return true;
    }
    return false;
}
const std::vector<uint8_t>& Sim::grid() {
    std::string key;
    for (const Obj* g : solid) key += std::to_string(g->id) + (g->kind == Kind::GATE && shut(*g) ? "s," : "o,");
    if (cells_.empty() || key != gridKey_) {
        gridKey_ = key; gridNo_++;
        cells_.resize(65536);
        for (int j = 0; j < 256; j++) for (int i = 0; i < 256; i++) cells_[j * 256 + i] = blockedCell(i, j);
    }
    return cells_;
}
bool Sim::wet(Point a, Point b) const {
    for (int k = 1; k < 9; k++) {
        double x = a.x + (b.x - a.x) * k / 8, z = a.z + (b.z - a.z) * k / 8;
        if (height(x, z) > -.1) return false;
        for (const Obj* g : solid) if (shut(*g) && gateDist(*g, x, z) < .3) return false;
    }
    return true;
}
static int cell(double v) { return int(clampd(std::floor(v + 128), 0, 255)); }
static Point centre(int n) { return {(n & 255) - 127.5, (n >> 8) - 127.5}; }

std::optional<std::vector<Point>> Sim::route(Point a, Point b, double reach) {          // A*
    const auto& G = grid();
    int s = cell(a.z) * 256 + cell(a.x);
    if (G[s]) {
        int q = s; double best = 1e9;
        for (int j = -3; j < 4; j++) for (int i = -3; i < 4; i++) {
            int n = s + j * 256 + i;
            if (n >= 0 && n < 65536 && !G[n] && i * i + j * j < best && wet(a, centre(n))) { best = i * i + j * j; q = n; }
        }
        s = q;
    }
    static std::vector<float> g; static std::vector<int> from;
    g.assign(65536, 1e9f); from.assign(65536, -1);
    double gx = b.x + 127.5, gz = b.z + 127.5;
    auto h = [&](int n) { return std::hypot((n & 255) - gx, (n >> 8) - gz); };
    using Item = std::pair<double, int>;
    std::vector<Item> H;
    auto push = [&](int n, double f) {
        H.push_back({f, n});
        size_t i = H.size() - 1;
        while (i) { size_t p = (i - 1) / 2; if (H[p].first <= f) break; H[i] = H[p]; i = p; }
        H[i] = {f, n};
    };
    auto pop = [&] {
        Item t = H[0], l = H.back();
        H.pop_back();
        if (!H.empty()) {
            size_t i = 0;
            for (;;) { size_t c = 2 * i + 1; if (c >= H.size()) break; if (c + 1 < H.size() && H[c + 1].first < H[c].first) c++; if (H[c].first >= l.first) break; H[i] = H[c]; i = c; }
            H[i] = l;
        }
        return t;
    };
    g[s] = 0; push(s, h(s));
    while (!H.empty()) {
        auto [f, n] = pop();
        if (f > g[n] + h(n) + 1e-3) continue;
        if (h(n) <= reach) {
            std::vector<Point> P;
            for (int k = n; k >= 0; k = from[k]) P.push_back(centre(k));
            std::reverse(P.begin(), P.end());
            return P;
        }
        int x = n & 255, y = n >> 8;
        for (int j = -1; j < 2; j++) for (int i = -1; i < 2; i++) {
            int X = x + i, Y = y + j;
            if ((!i && !j) || X < 0 || Y < 0 || X > 255 || Y > 255) continue;
            int m = Y * 256 + X;
            if (G[m] || (i && j && (G[y * 256 + X] || G[Y * 256 + x]))) continue;
            double c = g[n] + (i && j ? 1.414 : 1);
            if (c < g[m] - 1e-4) { g[m] = float(c); from[m] = n; push(m, c + h(m)); }
        }
    }
    return std::nullopt;
}
bool Sim::clear(Point a, Point b) {
    const auto& G = grid();
    int n = int(std::ceil(dist(a, b) * 2));
    if (!n) return true;
    for (int k = 0; k <= n; k++) if (G[cell(a.z + (b.z - a.z) * k / n) * 256 + cell(a.x + (b.x - a.x) * k / n)]) return false;
    return true;
}
bool Sim::goTo(Obj& e, Point t, double dt, double reach) {      // true if a way exists
    (void)dt;
    if (e.path.empty() || time > e.pathAt || e.pathGrid != gridNo_) {
        auto p = route(at(e), t, reach);
        e.path = p ? *p : std::vector<Point>{};
        e.pathAt = time + 1500; e.pathGrid = gridNo_;
    }
    if (e.path.empty()) { e.want = 0; e.turn = 0; return false; }
    while (e.path.size() > 1 && dist(at(e), e.path[0]) < 1.2) e.path.erase(e.path.begin());
    size_t k = 0;
    for (size_t i = std::min<size_t>(12, e.path.size() - 1); i > 0; i--) if (clear(at(e), e.path[i])) { k = i; break; }
    steer(e, e.path[k]);
    if (time > e.stuckAt) {
        if (e.lastPos && dist(at(e), *e.lastPos) < .3) e.backOff = time + 1600;
        e.lastPos = at(e); e.stuckAt = time + 2600;
    }
    if (time < e.backOff) e.want = -e.maxSpeed / 2;
    return true;
}

// ---- weapons: shells fly straight and hit whatever they meet (EXE 0x432BF0, 0x431BD0, 0x4323C0) ----
void Sim::shoot(Obj& e, double x0, double z0, double angle, double range, double damage, double speed, double arc) {
    double c = std::cos(angle * D2R), s = std::sin(angle * D2R), y1 = std::max(0., height(x0 + c * range, z0 + s * range));
    shots.push_back({x0, z0, e.y + .5, y1, x0, e.y + .5, z0, c, s, 0, range, speed / HOUR, arc, damage, e.side, &e});
}
void Sim::firePlayer(int k) {                           // no aiming help: every turret that can point this way fires at a fixed angle
    Obj& p = *player;
    if (!p.alive) return;
    double c = std::cos(p.h * D2R), s = std::sin(p.h * D2R);
    bool any = false;
    for (int i = 0; i < MOUNT_COUNT; i++) {
        const Mount& m = MOUNTS[i];
        if (!m.dirs[k] || time - p.lastFire[i] < GUN_RATE) continue;
        p.lastFire[i] = time; p.dirs[i] = k; any = true;
        shoot(p, p.x + c * m.f - s * m.l, p.z + s * m.f + c * m.l, p.h + FIRE_ANGLE[k], GUN_RANGE[k], m.damage, GUN_SPEED);
    }
    if (any) emit("gunPlayer", &p);
}
bool Sim::hittable(const Obj& o, int by) const {
    return o.alive && !o.hidden && o.maxHp > 0 && !(o.flags & 1) && (o.cls == SHIP || o.cls == STATIC) && o.side != by && o.side < 3 && !isCrate(o)
        && o.kind != Kind::RAFT && o.kind != Kind::SWITCH && o.kind != Kind::GATE && o.kind != Kind::WHIRLPOOL;
}
bool Sim::blocks(const Obj& o, int side) const {        // flag 1 = cannot be damaged, but still stops shells
    if (!o.alive || o.hidden || o.model.empty() || o.kind == Kind::WHIRLPOOL) return false;
    if (o.cls == SHIP && o.kind == Kind::GATE) return shut(o);
    return o.side != side && (o.cls == SHIP || (o.cls == STATIC && side == 1 && !isCrate(o) && o.maxHp > 0));
}
bool Sim::inBox(const Obj& o, double x, double z) const {
    double c = std::cos(o.h * D2R), s = std::sin(o.h * D2R), dx = x - o.x, dz = z - o.z;
    return std::abs(dx * c + dz * s - o.box.cx) < o.box.hx && std::abs(-dx * s + dz * c - o.box.cz) < o.box.hz;
}
double Sim::lead(const Obj& e, const Obj& t, double speed) const {
    double k = dist(e, t) / speed;
    return std::atan2(t.z + std::sin(t.h * D2R) * t.speed * k - e.z, t.x + std::cos(t.h * D2R) * t.speed * k - e.x) / D2R;
}
double Sim::swing(Obj& e, double a, double dt) {
    double d = wrap(a - e.aim), m = TURN * dt / HOUR;
    e.aim = std::abs(d) <= m ? a : e.aim + (d > 0 ? m : -m);
    return std::abs(wrap(a - e.aim));
}
bool Sim::fireAt(Obj& e, Obj& t) {                      // guns are already swinging; fire once they point within 5 degrees (EXE 0x4095F4)
    if (!e.main || e.main->damage <= 0 || e.main->velocity < 1000) return false;
    const Weapon& w = *e.main;
    double d = dist(e, t);
    if (!t.alive || time - e.lastFire[0] < w.reload || d >= std::max(w.sideRange, w.frontRange)) return false;
    if (std::abs(wrap(lead(e, t, w.velocity) - e.aim)) >= 5) return false;
    e.lastFire[0] = time;
    shoot(e, e.x, e.z, e.aim, d, w.damage, w.velocity, d * .01);
    emit("gunEnemy", &e);
    return true;
}
void Sim::guns(Obj& o, double dt) {
    Obj& p = *player;
    if (!o.main || o.main->damage <= 0 || o.main->velocity < 1000) return;
    const Weapon& w = *o.main;
    Pair R = o.radii.value_or(Pair{20, 20});
    double d = dist(o, p);
    if (o.cls == STATIC && o.kind == 1) {               // the three-barrelled ranging turret: a fan, each volley further out
        o.awake = p.alive && d < (o.awake ? R[0] : R[1]);
        if (!o.awake || time - o.lastFire[0] < w.reload) return;
        o.lastFire[0] = time;
        double far = RANGING_STEPS[o.step];
        for (double a : RANGING_FAN) shoot(o, o.x, o.z, o.h + a, far, w.damage, w.velocity, far * .01);
        o.step = (o.step + 1) % 4;
        emit("gunEnemy", &o);
        return;
    }
    if (p.alive && d < R[0]) { swing(o, lead(o, p, w.velocity), dt); if (o.cls == STATIC) fireAt(o, p); }
    else if (o.cls == SHIP) swing(o, o.h, dt);
}
void Sim::hurt(Obj& o, double n) {
    if (&o == player && time < o.safeUntil) return;
    o.hp -= n;
    if (o.hp > 0 || !o.alive) return;
    o.alive = false; o.diedAt = time;
    emit("explode", &o);
    if (&o == player) { lives--; emit("playerDied", &o); return; }
    score += int(std::floor(o.maxHp / 10 + .5));                                        // GUESS
    if (int k = raftsIn(o.kind)) release_.push_back({&o, k, time + 800});
}
void Sim::updateShots(double dt) {
    for (Shot& q : shots) {
        double step = q.speed * dt;
        int n = int(std::ceil(step / .15));
        for (int k = 0; k < n && !q.done; k++) {
            q.d = std::min(q.range, q.d + step / n);
            q.x = q.x0 + q.c * q.d; q.z = q.z0 + q.s * q.d;
            double f = q.d / q.range;
            q.y = q.y0 + (q.y1 - q.y0) * f + 4 * q.arc * f * (1 - f);
            Obj* hit = nullptr;
            for (Obj& o : objs) if (&o != q.owner && blocks(o, q.side) && inBox(o, q.x, q.z)) { hit = &o; break; }
            if (hit) { q.done = true; emitAt("hit", q.x, q.y, q.z); if (hittable(*hit, q.side)) hurt(*hit, q.damage); }
            else if (q.d >= q.range) { q.done = true; emitAt(height(q.x, q.z) < 0 ? "splash" : "dust", q.x, q.y1, q.z); }
        }
    }
    shots.erase(std::remove_if(shots.begin(), shots.end(), [](const Shot& q) { return q.done; }), shots.end());
}

// ---- the original mission scripts ----
void Sim::run(Obj& o) {
    auto it = S.scripts.find(o.script);
    if (it == S.scripts.end()) return;
    const Script& L = it->second;
    Obj& p = *player;
    Pair R = o.area ? *o.area : o.radii ? *o.radii : o.size ? *o.size : Pair{0, 0};
    auto near = [&](double r) { return p.alive && dist(o, p) < r; };
    auto points = [&](int g) {                          // a group's waypoints in order
        std::vector<Obj*> w;
        for (Obj* q : group(g)) if (q->cls == WPT) w.push_back(q);
        std::stable_sort(w.begin(), w.end(), [](Obj* a, Obj* b) { return a->order < b->order; });
        return w;
    };
    int i = 0;
    for (int n = 0; n < 60 && i >= 0 && i < int(L.size()); n++) {
        const auto& [op, a, b, yes, no] = L[i];
        bool r = true;
        if (op == "START" || op == "LABEL" || op == "GET PLR") {}
        else if (op == "END") return;
        else if (op == "GOTO") {
            int k = -1;
            for (size_t q = 0; q < L.size() && k < 0; q++) if (L[q].op == "LABEL" && L[q].a == a) k = int(q);
            i = k; continue;
        }
        else if (op == "FLAG IF") r = o.f[a];
        else if (op == "FLAG SET") o.f[a] = true;
        else if (op == "FLAG CLR") o.f[a] = false;
        else if (op == "MAX RESCUE") r = rescued > a;                                   // EXE 0x4079F0
        else if (op == "GATE OPEN" || op == "GATE CLOSE") {
            bool open = op == "GATE OPEN";
            for (Obj* g : group(o.group)) if (g->kind == Kind::GATE && g->opening != open) { g->opening = open; emit(open ? "gateOpen" : "gateClose", g); }
        }
        else if (op == "KILL") { o.alive = false; o.gone = true; return; }
        else if (op == "SEARCH") { r = near(o.cls == TRIG ? R[0] : R[1] != 0 ? R[1] : R[0]); if (r) o.target = &p; }
        else if (op == "INMYSEARCH" || op == "ENCOUNTER") r = near(R[0]);
        else if (op == "INENCOUNTER") r = near(R[1]);
        else if (op == "MSNBRIEF") emit("brief", &o);
        else if (op == "IDALIVE") r = std::any_of(objs.begin(), objs.end(), [&, a = a](const Obj& q) { return q.id == a && q.alive; });
        else if (op == "SHOWGRP") { for (Obj* g : group(a)) if (g->hidden == (b != 0)) { g->hidden = !b; if (b) emit("reveal", g); } }
        else if (op == "HIDEME") o.hidden = true;
        else if (op == "SHOWME") o.hidden = false;
        else if (op == "ISSWITCH") r = o.on;
        else if (op == "SwitchON") { o.on = a != 0; emit("switch", &o); }
        else if (op == "LIFETIME") r = time - (o.whirlAt > 0 ? o.whirlAt : o.born) > a;
        else if (op == "DOWHIRL") { o.whirlAt = time; state = State::Leaving; emit("whirl", &o); }
        else if (op == "NXTCHKPT") { win(); return; }
        else if (op == "GET WPT") {
            o.wpt = nullptr;
            for (Obj& q : objs) if (q.cls == WPT && (!o.wpt || dist(q, o) < dist(*o.wpt, o))) o.wpt = &q;
        }
        else if (op == "WPT SLUG") { auto w = points(o.scriptGroup); o.wpt = w.empty() ? nullptr : w[0]; }
        else if (op == "GO WPT") { r = o.wpt && dist(o, *o.wpt) < 2; if (o.wpt && !r && !o.goal) o.goal = o.wpt; }
        else if (op == "NEXT WPT") {
            if (o.wpt) { auto w = points(o.wpt->group); size_t k = std::find(w.begin(), w.end(), o.wpt) - w.begin(); if (!w.empty()) o.wpt = w[(k + 1) % w.size()]; }
        }
        else if (op == "ATTRACT") { o.goal = dist(o, p) > 5 ? &p : nullptr; if (!o.goal) o.idle = true; }
        else if (op == "MAIN FIRE") fireAt(o, o.target ? *o.target : p);
        else if (op == "SEC FIRE") {}                                                   // depth charges: only useful against submarines
        else if (op == "SHARK") { if (o.shark <= 0) { o.shark = time; emit("shark", &o); } }
        else if (op == "SINK") { o.alive = false; o.diedAt = time; emit("raftLost", &o); return; }
        else unknown.insert(op);
        i = r ? yes : no;
    }
}
void Sim::win() { if (state == State::Won) return; rescued += aboard; aboard = 0; state = State::Won; emit("won"); }   // EXE 0x405540

void Sim::step(double dt) {
    if (state == State::Won || state == State::Lost) return;
    time += dt;
    Obj& p = *player;
    solid.clear(); ready = true;
    for (Obj& o : objs) if (o.alive && !o.hidden && (o.kind == Kind::GATE || o.kind == Kind::PRISON || o.moves)) solid.push_back(&o);
    if (p.alive && state == State::Play) {
        p.want = clampd(p.want, -p.maxSpeed / REVERSE, p.maxSpeed + speedUp);
        p.turn = input.turn;
        for (int k = 0; k < 4; k++) if (input.fire[k]) firePlayer(k);
        move(p, dt);
    } else if (state == State::Play && time - p.diedAt > 3000) {
        if (lives <= 0) { state = State::Lost; emit("lost"); return; }
        p.alive = true; p.hp = p.maxHp; p.speed = p.want = 0; p.safeUntil = time + 3000;    // repaired where it sank (EXE 0x4343BE); RespawnInvincibleTime
        emit("respawn", &p);
    }
    bool think = std::floor(time / 100) != std::floor((time - dt) / 100);
    for (Obj& o : objs) {
        if (!o.alive || &o == &p) continue;
        if (think && !o.script.empty() && (!o.hidden || o.kind == Kind::WHIRLPOOL)) { o.goal = nullptr; o.idle = false; run(o); }
        if (o.hidden) continue;
        if (o.kind == Kind::GATE) o.open = clampd(o.open + (o.opening ? dt : -dt) / 2000, 0, 1);
        if (o.moves && !o.script.empty()) { o.turn = 0; o.want = 0; if (o.goal) goTo(o, at(*o.goal), dt, o.goal == &p ? 4 : 1.5); move(o, dt); }
        if (state == State::Play && o.side == 2 && (o.cls == STATIC || o.moves)) guns(o, dt);
        if (o.shark > 0 && time - o.shark > 4600 + 450 * o.bites) { o.bites++; emit("sharkBite", &o); }     // GUESS: exact moments
        if (!p.alive || state != State::Play) continue;
        double d = dist(o, p);
        if (o.kind == Kind::RAFT && d < 2.5) { o.alive = false; o.gone = true; aboard++; emit("raft", &o); }
        else if (o.kind == Kind::PORT && aboard && d < RESCUE_RADIUS && time - o.lastDrop > RESCUE_RATE) {   // EXE 0x403640
            o.lastDrop = time; aboard--; rescued++; score += RESCUE_VALUE; emit("rescued", &o);
        } else if (isCrate(o) && d < 1.8) {
            o.alive = false; o.gone = true;
            Event e{"crate"}; e.crate = o.kind; S.emit(e);
            if (o.kind == 11) lives++;
            else if (o.kind == 15) speedUp = 2500;
            else p.hp = std::min(p.maxHp, p.hp + (o.kind == 29 ? p.maxHp / 2 : p.maxHp));
        }
    }
    for (Release& q : release_) if (time > q.at && q.n > 0) {
        q.at = time + 250; q.n--;
        double n = rnd() * 360, r = q.o->r + 1 + rnd(), x = q.o->x, z = q.o->z;
        for (int k = 0; k < 24; k++) {
            double a = (n + k * 15) * D2R;
            x = q.o->x + std::cos(a) * r; z = q.o->z + std::sin(a) * r;
            if (height(x, z) < -.4 && route(at(p), {x, z}, 1)) break;
        }
        Obj& b = spawnType(SHIP, 216, x, z);
        b.script = "lifeboat"; b.h = n;                 // lifeboat.gle: sharks after 10 s, lost after 16 s (EXE 0x43FA60)
        emit("released", &b);
    }
    updateShots(dt);
}

// ---- autopilot ----
void Bot::step(double dt) {
    Obj& p = *s.player;
    if (!p.alive || s.state != State::Play) { s.input.fire = {}; return; }
    if (!s.ready) return;
    if (s.time >= next_) {
        next_ = s.time + 1000;
        auto A = [&](auto f) {
            std::vector<Obj*> v;
            for (Obj& o : s.objs) if (o.alive && !o.hidden && f(o)) v.push_back(&o);
            std::stable_sort(v.begin(), v.end(), [&](Obj* a, Obj* b) { return dist(*a, p) < dist(*b, p); });
            return v;
        };
        auto kind = [](int k) { return [k](const Obj& o) { return o.kind == k; }; };
        auto reach = [&](const std::vector<Obj*>& l, double r) -> std::optional<Goal> { for (Obj* o : l) if (s.route(at(p), at(*o), r)) return Goal{o, r}; return std::nullopt; };
        auto loose = A(kind(Kind::RAFT));
        Obj* exit = nullptr;
        for (Obj& o : s.objs) if (!exit && o.kind == Kind::WHIRLPOOL) exit = &o;
        std::vector<Obj*> close;
        for (Obj* o : loose) if (dist(*o, p) < 14) close.push_back(o);
        auto gates = s.group(5);
        bool opening = std::any_of(gates.begin(), gates.end(), [](Obj* g) { return g->opening; });
        goal_.reset();
        if (p.hp < p.maxHp * .5) goal_ = reach(A([](const Obj& o) { return o.cls == STATIC && (o.kind == 29 || o.kind == 12); }), 1.2);
        if (!goal_) goal_ = reach(close, 1.5);
        if (!goal_ && s.aboard) goal_ = reach(A(kind(Kind::PORT)), 5.2);
        if (!goal_ && s.rescued >= 5 && exit && s.route(at(p), at(*exit), 1.5)) goal_ = Goal{exit, 1};
        if (!goal_) goal_ = reach(loose, 1.5);
        if (!goal_) goal_ = reach(A([](const Obj& o) { return o.cls == SHIP && (o.kind == Kind::TRANSPORT || o.kind == Kind::PRISON); }), 5);
        if (!goal_ && !opening) goal_ = reach(A(kind(Kind::SWITCH)), 3);
        if (!goal_) goal_ = reach(A([](const Obj& o) { return o.moves && o.side == 2; }), 6);
        std::string n = goal_ ? goal_->o->model + "#" + std::to_string(goal_->o->id) : "none";
        if (n != was_) {
            was_ = n;
            char t[160];
            SDL_snprintf(t, sizeof t, "%.0fs %s @%.0f,%.0f r%d+%d", s.time / 1000, n.c_str(), p.x, p.z, s.rescued, s.aboard);
            log.push_back(t);
        }
    }
    if (goal_) { s.goTo(p, at(*goal_->o), dt, goal_->r); s.input.turn = p.turn; if (dist(p, *goal_->o) < goal_->r) p.want = 0; }
    else { s.input.turn = 0; p.want = 0; }
    if (goal_ && s.hittable(*goal_->o, 1) && dist(p, *goal_->o) < 7.5) {                // turn until the bow or a broadside bears
        Obj& o = *goal_->o;
        double b = std::atan2(o.z - p.z, o.x - p.x) / D2R - p.h, e = wrap(b);
        for (double a : {-70., 70.}) if (std::abs(wrap(b - a)) < std::abs(e)) e = wrap(b - a);
        bool back = int(std::floor(s.time / 2500)) % 2;
        s.input.turn = clampd(e * .05, -1, 1);
        p.want = std::abs(e) < 4 ? 0 : (back ? -1 : 1) * p.maxSpeed * .4;
    }
    if (s.time >= noiseAt_) { noiseAt_ = s.time + 400; noise_ = (s.rnd() - .5) * .5; }  // an unsteady hand, different for each seed
    s.input.turn = clampd(s.input.turn + noise_, -1, 1);
    for (int k = 0; k < 4; k++) s.input.fire[k] = std::any_of(s.objs.begin(), s.objs.end(), [&](const Obj& o) {
        return s.hittable(o, 1) && dist(o, p) - o.r * .5 < GUN_RANGE[k] + .8
            && std::abs(wrap(std::atan2(o.z - p.z, o.x - p.x) / D2R - p.h - FIRE_ANGLE[k])) < 4 + std::atan2(o.r * .7, dist(o, p)) / D2R;
    });
}
