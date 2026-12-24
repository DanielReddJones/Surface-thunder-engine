// Runs without waiting for the clock, prints what happened as JSON and can save one picture.
//   until=SECONDS seed=N bot          let the autopilot play
//   keys | check | die | whirl=MS | sharks=SECONDS      one subject each
//   at=X,Z,HEADING then=MS sail=left|on boom big top=HEIGHT zoom=0..1 size=WxH screen=brief|pause|end out=FILE.png    pictures
#include "game.h"
#include <cstdio>

namespace {
std::string num(double v, int digits = 2) { char t[40]; SDL_snprintf(t, sizeof t, "%.*f", digits, v); return t; }
std::string quote(const std::string& s) { std::string o = "\""; for (char c : s) { if (c == '"' || c == '\\') o += '\\'; o += c >= ' ' ? c : ' '; } return o + "\""; }
struct Notes {
    std::vector<std::string> rows;
    template <class... T> void add(T... v) { std::string s; ((s += (s.empty() ? "" : " | ") + str(v)), ...); rows.push_back(s); }
    static std::string str(const std::string& s) { return s; }
    static std::string str(const char* s) { return s; }
    static std::string str(bool b) { return b ? "yes" : "no"; }
    static std::string str(int v) { return std::to_string(v); }
    static std::string str(double v) { return num(v); }
};
}

int runTest(Game& g, Renderer& R, const std::map<std::string, std::string>& q, int w, int h) {
    g.test = true;
    Notes N;
    Sim& s = *g.sim;
    Obj& p = *s.player;
    auto has = [&](const char* k) { return q.count(k) > 0; };
    auto val = [&](const char* k, double d) { auto i = q.find(k); return i == q.end() || i->second.empty() ? d : SDL_atof(i->second.c_str()); };
    auto run = [&](double ms, auto f) { for (double i = 0; i < ms; i += 16) { g.tick(16); f(); } };
    auto wait = [&](double ms) { run(ms, [] {}); };
    auto park = [&](double x, double z, double a) { p.x = x; p.z = z; p.h = a; p.speed = p.want = 0; p.hp = p.maxHp; };
    auto tap = [&](SDL_Scancode k, double ms, bool shift = false) {
        g.keys[SDL_SCANCODE_LSHIFT] = shift;
        g.key(k, true, false, shift); wait(ms); g.key(k, false, false, shift);
        g.keys[SDL_SCANCODE_LSHIFT] = false;
    };
    auto find = [&](auto f) -> Obj& { for (Obj& o : s.objs) if (f(o)) return o; throw std::runtime_error("this mission has nothing to test here"); };
    uint64_t t0 = SDL_GetTicksNS();
    if (has("bot")) g.bot = std::make_unique<Bot>(s);

    if (has("keys")) {
        auto note = [&](const char* n) { N.add(n, p.x, p.z, p.h, p.want, int(s.shots.size())); };
        note("start"); tap(SDL_SCANCODE_UP, 1000, true); note("full ahead"); tap(SDL_SCANCODE_LEFT, 300); note("left"); tap(SDL_SCANCODE_RIGHT, 300); note("right");
        for (auto [k, n] : {std::pair{SDL_SCANCODE_W, "W"}, std::pair{SDL_SCANCODE_A, "A"}, std::pair{SDL_SCANCODE_S, "S"}, std::pair{SDL_SCANCODE_D, "D"}}) { g.key(k, true, false, false); wait(32); note(n); g.key(k, false, false, false); wait(900); }
        tap(SDL_SCANCODE_DOWN, 1500, true); note("all stop");
        tap(SDL_SCANCODE_M, 16); N.add("map", g.mapBig); tap(SDL_SCANCODE_M, 16);
        g.key(SDL_SCANCODE_ESCAPE, true, false, false); N.add("paused", g.paused());
        g.frame(0, w, h); g.key(SDL_SCANCODE_DOWN, true, false, false); g.key(SDL_SCANCODE_UP, true, false, false); g.key(SDL_SCANCODE_RETURN, true, false, false); N.add("resumed", !g.paused());
    }
    if (has("check")) {                                  // each rule on its own, with the ship parked where it matters
        wait(200);
        N.add("port treated as crate", isCrate(find([](const Obj& o) { return o.kind == Kind::PORT && o.cls == SHIP; })));
        const char* names[4] = {"forward", "right", "back", "left"};
        for (int k = 0; k < 4; k++) {
            wait(1000); park(-3.6, -60, 90); s.shots.clear(); s.firePlayer(k);
            auto was = s.shots;
            wait(200);
            std::set<int> angles;
            for (size_t i = 0; i < was.size() && i < s.shots.size(); i++) angles.insert(int(std::lround(wrap(std::atan2(s.shots[i].z - was[i].z, s.shots[i].x - was[i].x) / D2R - 90))));
            std::string l;
            for (int a : angles) l += std::to_string(a) + " ";
            N.add(names[k], int(was.size()), "shells, angle off bow", l);
        }
        wait(1000); park(-3.6, -60, 90);
        std::string t;
        g.key(SDL_SCANCODE_UP, true, false, false);
        for (int i = 0; i < 7; i++) { t += num(p.want / 100, 0) + " "; wait(112); }
        g.key(SDL_SCANCODE_UP, false, false, false);
        double want = p.want;
        wait(500); N.add("held throttle % every 0.1 s", t, "stays after release", p.want == want);
        p.want = 0;
        std::vector<Obj*> guns;
        for (Obj& o : s.objs) if (o.cls == STATIC && o.main && o.main->damage > 0 && !o.hidden && o.kind != 25 && o.side == 2) guns.push_back(&o);
        for (Obj* T : guns) {
            std::optional<std::array<double, 3>> best;
            for (int a = 0; a < 360; a += 10) {
                double x = T->x + 6 * std::cos(a * D2R), z = T->z + 6 * std::sin(a * D2R);
                if (s.height(x, z) < -.4 && (!best || std::abs(wrap(a - T->aim)) > std::abs(wrap((*best)[2] - T->aim)))) best = {x, z, double(a)};
            }
            if (!best) continue;
            park((*best)[0], (*best)[1], 0); s.shots.clear();
            double from = T->aim; int volley = 0; std::string fan;
            run(2600, [&] {
                int n = 0; std::string l;
                for (Shot& c : s.shots) if (c.owner == T && !c.seen) { n++; c.seen = true; l += num(wrap(std::atan2(c.s, c.c) / D2R - T->h), 1) + " "; }
                if (n) { volley = std::max(volley, n); fan = l; }
                p.hp = p.maxHp;
            });
            N.add(T->model + "#" + std::to_string(T->id), "volley", volley, T->kind == 1 ? "fan " + fan : "turned " + num(wrap(T->aim - from), 1) + ", error " + num(wrap(T->aim - (*best)[2]), 1));
        }
        Obj& sw = find([](const Obj& o) { return o.kind == Kind::SWITCH; });
        auto state = [&](const char* n) { std::string l; for (Obj* o : s.group(sw.group)) if (o->kind == Kind::GATE) l += o->opening ? "open " : "shut "; N.add(n, sw.on ? "green" : "red", l); };
        park(-3.6, -60, 90); wait(500); state("switch away"); park(sw.x + 2, sw.z, 0); wait(500); state("switch touched");
        s.shots.clear(); g.fx.clear();
    }
    if (has("whirl")) {                                  // sail into the whirlpool, then stop so many ms later
        Obj& o = find([](const Obj& o) { return o.kind == Kind::WHIRLPOOL; });
        o.hidden = false; park(o.x - 2.4, o.z, 60);
        for (int i = 0; i < 3000 && o.whirlAt <= 0; i += 16) g.tick(16);
        N.add("entered", o.whirlAt > 0);
        if (o.whirlAt <= 0) { o.whirlAt = s.time; s.state = State::Leaving; }
        double hp = p.hp; int i = 0;
        run(val("whirl", 1000), [&] { if (i % 400 < 16) { auto v = g.sinking(p); N.add(i, "distance", std::hypot(v[0] - o.x, v[1] - o.z), "turned", v[2], "size", v[3]); } i += 16; });
        N.add("won", s.state == State::Won, "damage while sinking", hp - p.hp);
    }
    if (has("sharks")) {                                 // sink the prison from afar and time what happens to its rafts
        Obj& o = find([](const Obj& o) { return o.kind == Kind::PRISON; });
        o.hidden = false;
        std::map<int, std::array<double, 4>> T;
        s.hurt(o, 1e9);
        run(val("sharks", 20) * 1000, [&] {
            p.hp = p.maxHp;
            for (Obj& r : s.objs) if (r.script == "lifeboat") {
                auto& t = T[r.id];
                t[0] = r.born; if (r.shark > 0) t[1] = r.shark; if (r.bites && t[2] <= 0) t[2] = s.time; if (!r.alive) t[3] = r.diedAt;
            }
        });
        for (auto& [id, t] : T) N.add("raft freed at", t[0] / 1000, "sharks after", (t[1] - t[0]) / 1000, "first bite", (t[2] - t[0]) / 1000, "lost after", (t[3] - t[0]) / 1000);
        for (Obj& r : s.objs) if (r.script == "lifeboat") { p.x = r.x - 5; p.z = r.z; p.h = 0; }
    }
    if (has("die")) for (int i = 0; i < 3; i++) { s.hurt(p, 1e9); N.add("died, lives left", s.lives); wait(6400); N.add("then alive", p.alive, "lost", s.state == State::Lost); }

    double minHp = p.hp; int off = 0;
    for (double until = val("until", 0) * 1000; s.time < until && s.state != State::Won && s.state != State::Lost;) { g.tick(16); minHp = std::min(minHp, p.hp); off += s.height(p.x, p.z) > 0; }
    if (has("at")) {
        double x = 0, z = 0, a = 0;
        SDL_sscanf(q.at("at").c_str(), "%lf,%lf,%lf", &x, &z, &a);
        park(x, z, a); g.fx.clear(); g.wakes.clear();
        run(val("then", 0), [&] { if (has("sail")) { g.bot.reset(); p.want = p.maxSpeed; g.keys[SDL_SCANCODE_LEFT] = q.at("sail") == "left"; } p.hp = p.maxHp; });
        if (has("boom")) { g.onEvent(Event{"explode", nullptr, true, x, 0, z + 4}); for (auto& f : g.fx) f.t = 450; }
    }
    g.mapBig = has("big"); g.top = val("top", 0);
    if (has("screen")) { const std::string& v = q.at("screen"); g.screen = v == "pause" ? Game::Screen::Pause : v == "end" ? Game::Screen::End : Game::Screen::Brief; }
    double simMs = double(SDL_GetTicksNS() - t0) / 1e6;
    uint64_t f0 = SDL_GetTicksNS();
    for (int i = 0; i < 40; i++) g.frame(5000 + i * 16, w, h);
    unsigned err = R.error();
    if (has("out") && !R.save(q.at("out"))) N.add("picture not saved", SDL_GetError());
    double frameMs = double(SDL_GetTicksNS() - f0) / 1e6 / 40;

    const char* states[] = {"play", "leaving", "won", "lost"};
    std::string o = "{\"state\":" + quote(states[int(s.state)]) + ",\"time\":" + num(s.time / 1000, 3) + ",\"rescued\":" + std::to_string(s.rescued) + ",\"aboard\":" + std::to_string(s.aboard) + ",\"lives\":" + std::to_string(s.lives)
        + ",\"score\":" + std::to_string(s.score) + ",\"minHp\":" + num(minHp, 0) + ",\"landSteps\":" + std::to_string(off) + ",\"pos\":[" + num(p.x, 1) + "," + num(p.z, 1) + "," + num(p.h, 1) + "],\"simMs\":" + num(simMs, 0)
        + ",\"frameMs\":" + num(frameMs) + ",\"calls\":" + std::to_string(R.calls) + ",\"glError\":" + std::to_string(err);
    auto list = [&](const char* k, auto& v) { o += std::string(",\"") + k + "\":["; bool first = true; for (auto& x : v) { o += (first ? "" : ",") + quote(x); first = false; } o += "]"; };
    list("notes", N.rows); list("unknown", s.unknown);
    if (g.bot) list("log", g.bot->log);
    o += ",\"counts\":{";
    bool first = true;
    for (auto& [k, v] : g.counts) { o += (first ? "" : ",") + quote(k) + ":" + std::to_string(v); first = false; }
    o += "}}\n";
    std::fputs(o.c_str(), stdout); std::fflush(stdout);
    if (has("report")) SDL_SaveFile(q.at("report").c_str(), o.data(), o.size());
    return err ? 1 : 0;
}
