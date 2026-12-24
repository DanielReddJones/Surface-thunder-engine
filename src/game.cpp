#include "game.h"

// ---- sound ----
Audio::~Audio() { for (auto* s : playing_) SDL_DestroyAudioStream(s); if (dev_) SDL_CloseAudioDevice(dev_); }
void Audio::open(const Archives& a) {
    a_ = &a;
    dev_ = SDL_OpenAudioDevice(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, nullptr);
    if (!dev_) SDL_Log("No sound: %s", SDL_GetError());
}
void Audio::play(const std::string& name, float gain) {
    if (!dev_) return;
    for (size_t i = 0; i < playing_.size();) {
        if (SDL_GetAudioStreamAvailable(playing_[i]) > 0) { i++; continue; }
        SDL_DestroyAudioStream(playing_[i]); playing_.erase(playing_.begin() + long(i));
    }
    if (playing_.size() >= 32) return;
    auto i = sounds_.find(name);
    if (i == sounds_.end()) {
        std::optional<Sound> s;
        try { if (const Bytes* b = a_->find("sounds", name + ".mgSnd")) s = readSound(*b); } catch (const std::exception& e) { SDL_Log("%s: %s", name.c_str(), e.what()); }
        i = sounds_.emplace(name, std::move(s)).first;
    }
    if (!i->second) return;
    const Sound& s = *i->second;
    SDL_AudioSpec spec{s.bits == 8 ? SDL_AUDIO_U8 : SDL_AUDIO_S16LE, s.channels, s.rate};
    SDL_AudioStream* st = SDL_CreateAudioStream(&spec, nullptr);
    if (!st) return;
    SDL_SetAudioStreamGain(st, gain);
    SDL_PutAudioStreamData(st, s.pcm.data(), int(s.pcm.size())); SDL_FlushAudioStream(st);
    if (SDL_BindAudioStream(dev_, st)) playing_.push_back(st); else SDL_DestroyAudioStream(st);
}

// ---- start ----
Game::Game(const Archives& a, Renderer& r, const Settings& s) : zoom(s.zoom), R(r), set_(s) {
    templates_ = readTemplates(a); scripts_ = readScripts(a); mission = readMission(a, templates_, s.mission);
    makeLook();
    for (const char* n : {"fireball", "splash3", "missile", "shark", "liferaft", "skybackdrop", "additivesky", "gate1wallleft", "gate1wallright", "caustic1", "caustic2", "churn", "wake1", "blacksmoke", "frame", "mappointer", "fredonianflag", "enemyflag"})
        if (!R.load(a, n)) throw std::runtime_error(std::string("Objects.mgf has no ") + n);
    mapPic_ = R.load(a, s.mission);
    for (auto& o : mission.objects) for (auto* k : {&o.model, &o.wreck}) if (!k->empty() && !R.load(a, *k)) SDL_Log("The game refers to %s but does not have it", k->c_str());
    terrain_ = std::make_unique<Terrain>(R, mission, a);

    const Bytes* f = a.find("fonts", "Century_Gothic14Bold.mgFont");
    need(f, "Fonts.mgf is missing or incomplete");
    font_ = readFont(*f);
    fontTex_ = R.texture(font_.glyphs.image, false, false);
    Image dark = font_.glyphs.image;
    for (size_t i = 0; i < dark.rgba.size(); i += 4) { dark.rgba[i] = uint8_t(8 * dark.rgba[i + 3] / 255); dark.rgba[i + 1] = dark.rgba[i + 2] = 0; }
    fontDark_ = R.texture(dark, false, false);
    auto pic = [&](const char* n) {
        const Bytes* b = a.find("sprites", std::string(n) + ".mgs");
        need(b, "Sprites.mgf is missing or incomplete");
        Sheet t = readSprite(*b);
        return Pic{R.texture(t.image, false, false), t.image.w, t.image.h};
    };
    icon_ = pic("PU_Health"); meter_ = pic("HealthMeter"); raft_ = pic("liferaft"); flag_ = pic("Flag"); ship_ = pic("ExtraShip");
    if (!s.silent) audio_.open(a);
    restart();
}
void Game::restart() {
    auto size = [this](const std::string& m) { Model* q = m.empty() ? nullptr : R.model(modelKey(m)); return q ? &q->data : nullptr; };
    SimSetup S{mission, templates_, scripts_,
        [this](double x, double z) { return terrain_->height(x, z); },
        [size](const std::string& m) { auto* q = size(m); return q ? std::min(6., std::max(q->hi[0] - q->lo[0], q->hi[2] - q->lo[2]) / 2) : 0.; },
        [size](const std::string& m) { auto* q = size(m); return q ? Box{(q->hi[0] + q->lo[0]) / 2, -(q->hi[2] + q->lo[2]) / 2, (q->hi[0] - q->lo[0]) / 2, (q->hi[2] - q->lo[2]) / 2} : Box{}; },
        [this](const Event& e) { onEvent(e); }};
    bool hadBot = bot != nullptr;
    bot.reset();
    sim = std::make_unique<Sim>(std::move(S), set_.seed);
    if (hadBot) bot = std::make_unique<Bot>(*sim);
    fx.clear(); wakes.clear(); counts.clear(); releaseKeys();
    cam_.set = false; msgLeft_ = 0; screen = Screen::None; sel_ = 0; mapBig = false;
    for (int i = 0; i < MOUNT_COUNT; i++) shown_[i] = FIRE_ANGLE[sim->player->dirs[i]];
}

// ---- look: every number comes from the mission's own tuning file; the fallbacks are the ones built into the game ----
double Game::tune(const char* s, const char* k, double d) const {
    auto i = mission.tuning.find(s);
    if (i == mission.tuning.end()) return d;
    auto j = i->second.find(k);
    return j == i->second.end() ? d : j->second;
}
void Game::makeLook() {
    auto col = [&](const char* s, double r, double g, double b) { return V3{float(tune(s, "color.Red", r) / 255), float(tune(s, "color.Green", g) / 255), float(tune(s, "color.Blue", b) / 255)}; };
    const double FAR_ = 64, scale = tune("map", "scale", 200), div = tune("map", "div", 15), base = tune("map", "base", 1);
    view_ = {tune("view", "minView.dist", 3), tune("view", "minView.pitch", 13), tune("view", "maxView.dist", 7.25), tune("view", "maxView.pitch", 24), tune("view", "RubberBandRadius", 4) / 2};
    L.amb = col("ambLightColor", 60, 60, 60); L.ambObj = col("ambObjLightColor", 80, 80, 80); L.sun = col("mainLightColor", 190, 120, 80);
    L.dir = {2 / 3.f, 1 / 3.f, -2 / 3.f};                // EXE 0x41EDAA: (2, 1, 2)
    L.fog = {float(tune("fog", "fogColor.red", 150) / 255), float(tune("fog", "fogColor.green", 80) / 255), float(tune("fog", "fogColor.blue", 20) / 255)};
    bool fog = tune("fog", "fogEnable", 1) != 0, dist = tune("map", "distalpha_on", 1) != 0;
    L.fogFrom = fog ? tune("fog", "fogRange.min", .4) * FAR_ : 1e6; L.fogTo = fog ? tune("fog", "fogRange.max", .65) * FAR_ : 2e6;
    L.deep = tune("map", "underwaterFactor", 5); L.swaySpeed = tune("underwater", "SpeedFactor", .005) * 1000;
    L.sway = {float(tune("underwater", "SpeedScaleFactor.x", .1)), float(tune("underwater", "SpeedScaleFactor.y", 0)), float(tune("underwater", "SpeedScaleFactor.z", .1))};
    L.shipOff = {float(tune("shipLight", "offset.x", 0)), float(tune("shipLight", "offset.y", 0)), float(tune("shipLight", "offset.z", 0))};
    L.shipRadius = tune("shipLight", "radius", 30); L.shipCol = col("shipLight", 255, 255, 255);
    // colours of the Water*.npf textures
    L.waterCol = mission.prefix == "Tr" ? V3{0, 222 / 255.f, 1} : mission.prefix == "Ar" ? V3{0, 0, 55 / 255.f} : V3{0, 114 / 255.f, 230 / 255.f};
    L.waterAlpha = dist ? V3{float(base), float(div), float(scale)} : V3{150, 1, 0}; L.waterSolid = dist ? (255 - base) / scale * div : 60;
    L.caustic = tune("caustic", "enabled", 64) != 0; L.causticU = tune("caustic", "UOffsetFactor", .000035); L.causticV = tune("caustic", "VOffsetFactor", .000041);
}

// ---- what happens ----
void Game::onEvent(const Event& e) {
    static const std::map<std::string, std::vector<const char*>> SOUNDS = {
        {"gunPlayer", {"GunfireLarge1", "GunfireLarge2", "GunfireLarge3"}}, {"gunEnemy", {"GunfireMedium1", "GunfireMedium2"}}, {"hit", {"ExplosionSmall1", "ExplosionSmall2"}},
        {"explode", {"ExplosionLarge1", "ExplosionLarge2", "ExplosionLarge3"}}, {"splash", {"SplashLarge1"}}, {"raft", {"LifeBoatPickUp"}}, {"rescued", {"LifeBoatDropOff"}},
        {"gateOpen", {"GateOpen"}}, {"gateClose", {"GateClose"}}, {"crate", {"PowerUp"}}, {"whirl", {"Whirlpool"}}, {"shark", {"SharkMove"}},
        {"sharkBite", {"SharkBite1", "SharkBite2", "SharkBite3"}}, {"playerDied", {"PlayerDie1"}}, {"switch", {"FE_Press"}}, {"won", {"Halleluiah"}}};
    const std::string& n = e.name;
    counts[n]++;
    auto s = SOUNDS.find(n);
    if (s != SOUNDS.end() && !test) {
        double g = .5, d = e.hasPos ? dist(Point{e.x, e.z}, at(*sim->player)) : 0;
        if (d <= 40) audio_.play(s->second[size_t(SDL_rand(int(s->second.size())))], float(g / (1 + d / 10)));
    }
    auto add = [&](const char* m, double size, double life, double y) { fx.push_back({m, size, life, 0, e.x, e.y + y, e.z}); };
    if (n == "hit") add("fireball", 45, 450, .3);
    if (n == "dust") add("fireball", 20, 300, .3);
    if (n == "splash") add("splash3", 2.2, 900, 0);
    if (n == "explode") { add("fireball", 110, 1100, .8); add("fireball", 80, 900, 1.6); add("blacksmoke", 14, 2200, 1); }
    if (n == "brief" && !test) { screen = Screen::Brief; sel_ = 0; }
    if (n == "raft") say("Life raft aboard. Take it to a friendly port.");
    if (n == "rescued") say("Rescued: " + std::to_string(sim->rescued));
    if (n == "gateOpen") say("A gate is opening.");
    if (n == "gateClose") say("A gate has closed.");
    if (n == "crate") say(e.crate == 11 ? "Extra ship" : e.crate == 12 ? "Fully repaired" : e.crate == 29 ? "Repaired" : "Engines improved");
    if (n == "raftLost") say("A life raft was lost to the sharks.");
    if (n == "reveal" && e.o && e.o->cls == STATIC) say("Hidden guns!");
    if (n == "released") say("Survivors in the water. Hurry!");
    if ((n == "won" || n == "lost") && !test) { screen = Screen::End; sel_ = 0; }
}
void Game::tick(double dt) {
    if (bot) bot->step(dt); else readKeys(dt);
    sim->step(dt);
    for (Effect& f : fx) f.t += dt;
    fx.erase(std::remove_if(fx.begin(), fx.end(), [](const Effect& f) { return f.t >= f.life; }), fx.end());
    wakeStep(dt);
}

// ---- controls: the original's default keys ----
void Game::releaseKeys() { keys.fill(false); held_ = 0; }
void Game::key(SDL_Scancode c, bool down, bool repeat, bool shift) {
    if (c <= SDL_SCANCODE_UNKNOWN || c >= SDL_SCANCODE_COUNT) return;
    if (!down) { keys[c] = false; return; }
    if (screen != Screen::None) {
        int n = int(buttons().size());
        if (c == SDL_SCANCODE_DOWN || c == SDL_SCANCODE_RIGHT) sel_ = (sel_ + 1) % n;
        if (c == SDL_SCANCODE_UP || c == SDL_SCANCODE_LEFT) sel_ = (sel_ + n - 1) % n;
        if (repeat) return;
        if (c == SDL_SCANCODE_RETURN || c == SDL_SCANCODE_KP_ENTER || c == SDL_SCANCODE_SPACE) choose(sel_);
        else if (c == SDL_SCANCODE_ESCAPE && screen != Screen::End) choose(0);
        return;
    }
    keys[c] = true;
    if (!repeat && (c == SDL_SCANCODE_UP || c == SDL_SCANCODE_DOWN)) { held_ = 0; throttle(c == SDL_SCANCODE_UP ? 1 : -1, shift); }
    if (c == SDL_SCANCODE_M && !repeat) mapBig = !mapBig;
    if (c == SDL_SCANCODE_ESCAPE && !repeat) { screen = Screen::Pause; sel_ = 0; releaseKeys(); }
    if (c == SDL_SCANCODE_KP_PLUS || c == SDL_SCANCODE_EQUALS) zoom = std::max(0., zoom - .06);
    if (c == SDL_SCANCODE_KP_MINUS || c == SDL_SCANCODE_MINUS) zoom = std::min(1., zoom + .06);
}
void Game::mouse(double x, double y, bool click) {
    if (screen == Screen::None) return;
    x *= W_; y *= 480;
    for (size_t i = 0; i < buttonAt_.size(); i++) {
        auto& b = buttonAt_[i];
        if (x >= b[0] && x < b[0] + b[2] && y >= b[1] && y < b[1] + b[3]) { sel_ = int(i); if (click) choose(int(i)); return; }
    }
}
std::vector<std::string> Game::buttons() const {
    switch (screen) {
    case Screen::Brief: return {"Start"};
    case Screen::Pause: return {"Resume", "Start again", "Quit"};
    case Screen::End: return {"Play again", "Quit"};
    default: return {};
    }
}
void Game::choose(int i) {
    std::string b = buttons()[size_t(i)];
    if (b == "Quit") quit = true;
    else if (b == "Play again" || b == "Start again") restart();
    else { screen = Screen::None; buttonAt_.clear(); releaseKeys(); }
}
// The original repeats the throttle action for as long as the key is down (EXE 0x446CA0, 0x438500, 0x438560). GUESS: one step per 100 ms.
void Game::throttle(int d, bool shift) {
    Obj& p = *sim->player;
    double max = p.maxSpeed + sim->speedUp;
    p.want = shift ? (d > 0 ? max : 0) : clampd(p.want + d * p.accel, -p.maxSpeed / REVERSE, max);
}
void Game::readKeys(double dt) {
    int d = int(keys[SDL_SCANCODE_UP]) - int(keys[SDL_SCANCODE_DOWN]);
    bool shift = keys[SDL_SCANCODE_LSHIFT] || keys[SDL_SCANCODE_RSHIFT];
    if (d && !shift) { held_ += dt; while (held_ >= 100) { held_ -= 100; throttle(d, false); } } else held_ = 0;
    sim->input.turn = int(keys[SDL_SCANCODE_LEFT]) - int(keys[SDL_SCANCODE_RIGHT]);
    sim->input.fire = {keys[SDL_SCANCODE_W], keys[SDL_SCANCODE_D], keys[SDL_SCANCODE_S], keys[SDL_SCANCODE_A]};
}

// ---- drawing ----
// The ship in the whirlpool (EXE 0x42D620, 0x42A860): it spins ever faster, slides to the middle and shrinks away in 2 s
std::array<double, 4> Game::sinking(const Obj& o) const {
    const Obj* w = nullptr;
    if (sim->state != State::Play) for (const Obj& q : sim->objs) if (q.whirlAt > 0) { w = &q; break; }
    if (!w) return {o.x, o.z, 0, 1};
    double t = (sim->time - w->whirlAt) / 1000, m = std::min(t, 2.) * .35;
    return {o.x + (w->x - o.x) * m, o.z + (w->z - o.z) * m, 150 * t + 75 * t * t, std::max(0., 1 - t / 2)};
}
void Game::drawObject(const Obj& o, double ms) {
    const Obj& p = *sim->player;
    Model* m = R.model(modelKey(!o.alive && !o.wreck.empty() ? o.wreck : o.model));
    bool whirl = o.kind == Kind::WHIRLPOOL, me = &o == &p;
    if (!m || o.hidden || o.gone || (whirl && o.whirlAt <= 0 && dist(o, p) > 45)) return;
    double y0 = o.y + (o.cls == SHIP && (o.moves || o.kind == Kind::RAFT) ? std::sin(ms / 700 + o.id) * .04 : 0), y = y0, roll = o.roll, s = 1, x = o.x, z = o.z, turn = 0;
    if (!o.alive && o.wreck.empty()) { double k = (ms - o.diedAt) / 3000; if (k > 1) return; y -= k * 1.6; roll += k * 40; }
    if (me) { auto q = sinking(o); x = q[0]; z = q[1]; turn = q[2]; s = q[3]; if (s <= 0) return; }
    if (me && ms < o.safeUntil && int(ms / 120) % 2) return;
    double spin = (isCrate(o) ? ms / 1400 : 0) + (whirl ? ms / 400 : 0);
    if (whirl) { s = 24; y += .05; }
    int gun = 0;
    Opt opt;
    opt.frame = o.kind == Kind::SWITCH && o.on ? 1 : 0;  // Switch.npf: picture 0 is red, 1 is green
    opt.node = [&](const Node& n) -> std::optional<M4> {
        auto yaw = [](double a) { return M4::trs(0, 0, 0, a); };
        if (o.kind == Kind::GATE && n.kind & 0x80) return yaw((n.t[0] > 0 ? 1 : -1) * o.open * 1.65);
        if (me) { if (n.kind == 1 && gun < MOUNT_COUNT) return yaw(shown_[size_t(gun++)] * D2R); }
        else if (n.kind & 1 && o.main) return yaw((o.aim - o.h) * D2R);
        if (n.kind & 4) return yaw(ms / 900);
        return std::nullopt;
    };
    R.draw(*m, M4::trs(x, y, -z, (o.h + turn) * D2R + spin, roll * D2R, s, whirl ? 1 : s, s), opt);
    drawFlag(o, *m);
    if (o.kind == Kind::GATE) for (auto [n, k] : {std::pair{"gate1wallleft", -3.3}, std::pair{"gate1wallright", 3.3}})      // GUESS: spacing
        R.draw(*R.model(n), M4::trs(o.x, y, -o.z, o.h * D2R) * M4::trs(k, 0, 0));
    if (o.kind == Kind::RAFT && o.shark > 0) {           // two sharks (EXE 0x4072E0); GUESS: how they circle
        double t = (ms - o.shark) / 1000, up = std::min(1., t / 1.5), r = 2.2 - std::min(1.2, t * .24);
        for (int k = 0; k < 2; k++) {
            double a = t * 1.5 + k * PI;
            Opt f; f.frame = int(ms / 60) + k * 8;
            R.draw(*R.model("shark"), M4::trs(o.x + std::cos(a) * r, y - y0 - .02 - (1 - up) * .5, -(o.z + std::sin(a) * r), a + PI / 2), f);
        }
    }
}
// The game raises a flag on bases by itself: the lifeboat flag on friendly ports, the enemy's on their docks, shipyards, submarine pens and prisons (EXE 0x43E3C0)
void Game::drawFlag(const Obj& o, const Model& m) {
    bool port = o.kind == Kind::PORT, base = o.kind == 13 || o.kind == 14 || o.kind == 16 || o.kind == Kind::PRISON;
    if (o.cls != SHIP || !o.alive || !(port || base) || o.side != (port ? 1 : 2)) return;
    double d = (m.data.hi[0] - m.data.lo[0]) * (o.kind == Kind::PRISON ? .333 : .25), h = o.h * D2R;
    Opt f; f.anim = sim->time / 90;
    R.draw(*R.model(port ? "fredonianflag" : "enemyflag"), M4::trs(o.x - std::cos(h) * d, o.y + m.data.deck, -(o.z - std::sin(h) * d), h + PI / 2), f);
}

// Ship wake (EXE 0x42FF70, 0x42B720): foam every 100 ms and bow waves every 250 ms, left where they were made
void Game::wakeStep(double dt) {
    static const struct { double faster, grow, fade, life; bool playerOnly; } WAVE[4] = {{1000, 1.5, 55, 3000, false}, {1500, 3, 55, 2500, false}, {3000, 6, 75, 2000, true}, {5000, 10, 100, 1500, true}};
    for (Wake& w : wakes) w.t += dt;
    wakes.erase(std::remove_if(wakes.begin(), wakes.end(), [](const Wake& w) { return w.t >= w.life || w.a - w.fade * w.t / 1000 <= 0; }), wakes.end());
    for (Obj& o : sim->objs) {
        double v = std::abs(o.speed);
        bool me = &o == sim->player;
        if (v <= 0 || !o.alive || o.hidden || o.gone || o.cls != SHIP || o.kind == Kind::RAFT || o.kind == Kind::WHIRLPOOL || (me ? sim->state != State::Play : dist(o, *sim->player) > 17)) continue;
        if ((o.foamAt += dt) >= 100) { o.foamAt = 0; wakes.push_back({false, o.x, o.z, SDL_randf() * 360., 1, v * 1e-4 + .1, 150, 55, 3000, 0}); }
        if ((o.waveAt += dt) >= 250) { o.waveAt = 0; for (auto& w : WAVE) if (v > w.faster && (me || !w.playerOnly)) wakes.push_back({true, o.x, o.z, o.h - 90, .05, w.grow, 150, w.fade, w.life, 0}); }
    }
}

void Game::frame(double now, int w, int h) {
    const Obj& p = *sim->player;
    double dt = std::min(100., last_ ? now - *last_ : 0), ms = sim->time;
    last_ = now; msgLeft_ -= dt;
    if (!cam_.set) cam_ = {true, p.h, p.x, p.z};
    auto ease = [&](double tau) { return 1 - std::exp(-dt / tau); };
    cam_.h += wrap(p.h - cam_.h) * ease(260); cam_.x += (p.x - cam_.x) * ease(72); cam_.z += (p.z - cam_.z) * ease(72);
    for (int i = 0; i < MOUNT_COUNT; i++) shown_[i] += wrap(FIRE_ANGLE[p.dirs[i]] - shown_[i]) * ease(39);
    // Zooming out also raises the camera (EXE 0x434C72): distance and pitch run together between the tuning file's two views
    double a = cam_.h * D2R, k = view_.nearDist + (view_.farDist - view_.nearDist) * zoom, pitch = (view_.nearPitch + (view_.farPitch - view_.nearPitch) * zoom) * D2R;
    std::array<double, 3> at{cam_.x + std::cos(a) * view_.ahead, 0, -(cam_.z + std::sin(a) * view_.ahead)};
    Camera c{2 * std::atan(.75 / 1.6), {at[0] - std::cos(a) * k * std::cos(pitch), k * std::sin(pitch), at[2] + std::sin(a) * k * std::cos(pitch)}, at};   // EXE: focal length is 0.8 x the width of a 4:3 screen
    if (top > 0) { at = {cam_.x, 0, -cam_.z}; c.eye = {cam_.x, top, -cam_.z + .01}; c.at = at; }
    L.shipAt = {float(p.x + L.shipOff[0]), float(p.y + L.shipOff[1]), float(-(p.z + L.shipOff[2]))};
    Look look = L;
    if (top > 0) { look.fogFrom = 500; look.fogTo = 900; }
    R.begin(w, h, c, look, ms / 1000);

    Opt sky; sky.mode = Mode::Sky;
    Opt skyAdd; skyAdd.mode = Mode::SkyAdd; skyAdd.tint[3] = 180 / 255.f;
    R.sky(true);
    R.draw(*R.model("skybackdrop"), M4::trs(at[0], -1.5, at[2], 0, 0, 8.51, 4.1, 8.51), sky);
    R.draw(*R.model("additivesky"), M4::trs(at[0], -1.5, at[2], PI, 0, 8.5, 4, 8.5), skyAdd, true);     // EXE 0x43A911
    R.sky(false);

    double fx0 = std::cos(a), fz0 = std::sin(a), side = double(w) / h * .47, limit = top > 0 ? 200 : 48;
    auto seen = [&](double x, double z, double m) {
        double dx = x - at[0], dz = z + at[2], f = dx * fx0 + dz * fz0 + k;
        return std::hypot(dx, dz) < limit + m - 4 && (top > 0 || (f > -m && std::abs(dz * fx0 - dx * fz0) < f * side + m * 1.5 + 2));
    };
    std::vector<const Terrain::Block*> shown;
    for (auto& t : terrain_->ground) if (seen(t.x, t.z, t.r + 1)) shown.push_back(&t);
    R.lights(true);
    for (auto* t : shown) R.draw(*t->m, t->M);
    if (L.caustic) {                                     // two layers of moving light on everything under water, as far as the water can be seen through (EXE 0x43BE10)
        double v = std::fmod(ms * L.causticV, 1);
        Opt o[2];
        for (int i = 0; i < 2; i++) {
            o[i].mode = Mode::Caustic; o[i].blend = Blend::Additive; o[i].tint[3] = 50 / 255.f; o[i].tex = R.model(i ? "caustic2" : "caustic1")->mats.at(0).tex;
            o[i].uv = std::array<float, 4>{1, 1, float(i ? std::cos(ms * L.causticU) : std::sin(ms * L.causticU)), float(i ? 1 - v : v)};
        }
        for (auto* t : shown) if (t->wet && std::hypot(t->x - at[0], -t->z - at[2]) < L.waterSolid + t->r) for (auto& q : o) R.draw(*t->m, t->M, q, true);
    }
    R.lights(false);
    for (const Obj& o : sim->objs) if (!o.model.empty() && !(isCrate(o) && !o.alive) && seen(o.x, o.z, 5)) drawObject(o, ms);
    R.water(at[0], at[2]);
    for (size_t i = 0; i < wakes.size(); i++) {
        const Wake& q = wakes[i];
        double t = q.t / 1000, s = q.size + q.grow * t;
        Opt o; o.blend = Blend::Additive; o.mode = Mode::Add; o.tint[3] = float((q.a - q.fade * t) / 255);
        R.draw(*R.model(q.wave ? "wake1" : "churn"), M4::scaled(q.x, .02 + double(i % 50) * .0004, -q.z, q.h * D2R, 0, s), o, true);
    }
    for (const Shot& q : sim->shots) R.draw(*R.model("missile"), M4::scaled(q.x, q.y, -q.z, std::atan2(q.s, q.c) - PI / 2, 0, 1.6));
    for (const Effect& f : fx) {
        double q = f.t / f.life;
        Opt o;
        if (f.m == "splash3") { o.frame = int(q * 99); R.draw(*R.model(f.m), M4::scaled(f.x, 0, -f.z, 0, 0, f.s), o); }
        else if (f.m == "blacksmoke") { o.mode = Mode::Plain; o.blend = Blend::Alpha; o.tint = {.72f, .72f, .72f, float(std::min(1., 2 - 2 * q) * .9)}; R.draw(*R.model(f.m), M4::scaled(f.x, f.y + q * 1.2, -f.z, a - PI / 2, -pitch, f.s * (.6 + q)), o); }
        else { o.frame = int(q * 15); o.blend = Blend::Additive; o.mode = Mode::Add; R.draw(*R.model(f.m), M4::scaled(f.x, f.y, -f.z, a - PI / 2, -pitch, f.s), o); }
    }
    R.end();
    drawMap();
    drawHud(now);
}

// The mission's own chart in its frame: tilted in the corner and following the ship, or flat and whole (EXE 0x423480, 0x423A40)
void Game::drawMap() {
    if (!mapPic_) return;
    const Obj& p = *sim->player;
    double w = R.width, h = R.height, s = h / 480, size = mapBig ? 10 : 4, part = mapBig ? 1 : 4, tilt = (mapBig ? 89.9 : 35) * D2R;
    double cx = mapBig ? w / 2 : w - 640 * s / 7, cy = mapBig ? h / 2 : h - 480 * s / 7;
    M4 P = M4::persp(2 * std::atan(240 / 512.), w / h, .1, 20);
    P.m[8] = float(-(2 * cx / w - 1)); P.m[9] = float(-(1 - 2 * cy / h));
    R.clearDepth(); R.camera(P, M4::look({0, 4 * std::sin(tilt), 4 * std::cos(tilt)}, {0, 0, 0}));
    double lim = 128 - 128 / part, mx = clampd(p.x, -lim, lim), mz = clampd(p.z, -lim, lim), o = part / 1000 * size, half = .5 - .5 / part;
    Opt solid; solid.mode = Mode::Plain; solid.blend = Blend::Alpha; solid.tint[3] = 165 / 255.f;
    Opt chart = solid; chart.uv = std::array<float, 4>{float(1 / part), float(1 / part), float(half + mx / 256), float(half - mz / 256)};
    Opt pointer; pointer.mode = Mode::Plain;
    R.draw(*mapPic_, M4::scaled(0, 0, 0, 0, 0, size), chart, true); R.draw(*R.model("frame"), M4::scaled(0, .01, 0, 0, 0, size), solid, true);
    R.draw(*R.model("mappointer"), M4::scaled((p.x - mx) * o, .02, -(p.z - mz) * o, (p.h + 90) * D2R, 0, .75), pointer, true);
}

// ---- text and instruments, laid out for a screen 480 high and enlarged to the window (EXE 0x4222D0) ----
static int letter(const Font& f, char c) {
    int k = uint8_t(c);
    if (k == 0x91 || k == 0x92) k = '\''; else if (k == 0x93 || k == 0x94) k = '"'; else if (k == 0x96 || k == 0x97) k = '-';
    k -= f.first;
    return k < 0 || k >= int(f.metrics.size()) ? -1 : k;
}
double Game::textWidth(const std::string& t) const { double w = 0; for (char c : t) { int i = letter(font_, c); if (i >= 0) w += font_.metrics[size_t(i)][0]; } return w; }
void Game::text(const std::string& t, double x, double y, double align, std::array<float, 4> col) {
    const Sheet& g = font_.glyphs;
    x -= textWidth(t) * align;
    for (int pass = 0; pass < 2; pass++) {
        double q = x, d = pass ? 0 : 1;
        for (char c : t) {
            int i = letter(font_, c);
            if (i < 0) continue;
            double u = i % g.cols * (g.w + 2 * g.pad) + g.pad, v = i / g.cols * (g.h + 2 * g.pad) + g.pad;   // half a pixel of the empty border is included for soft edges
            R.picture(pass ? fontTex_ : fontDark_, q + font_.metrics[size_t(i)][1] + d - .5, y + d - .5, g.w + 1, g.h + 1, (u - .5) / g.image.w, (v - .5) / g.image.h, (u + g.w + .5) / g.image.w, (v + g.h + .5) / g.image.h, pass ? col : std::array<float, 4>{1, 1, 1, col[3]});
            q += font_.metrics[size_t(i)][0];
        }
    }
}
std::vector<std::string> Game::wrapText(const std::string& t, double width) const {
    std::vector<std::string> out;
    size_t p = 0;
    while (p <= t.size()) {
        size_t e = std::min(t.find('\n', p), t.size());
        std::string line, para = t.substr(p, e - p);
        for (size_t i = 0; i < para.size();) {
            size_t k = std::min(para.find_first_of(" \r\t", i), para.size());
            std::string word = para.substr(i, k - i);
            i = k + 1;
            if (word.empty()) continue;
            if (!line.empty() && textWidth(line + " " + word) > width) { out.push_back(line); line.clear(); }
            line += (line.empty() ? "" : " ") + word;
        }
        out.push_back(line);
        p = e + 1;
    }
    while (!out.empty() && out.back().empty()) out.pop_back();
    return out;
}
static std::array<float, 4> rgb(uint32_t c, float a = 1) { return {float(c >> 16 & 255) / 255, float(c >> 8 & 255) / 255, float(c & 255) / 255, a}; }
void Game::drawHud(double) {
    const Obj& p = *sim->player;
    R.begin2D(480);
    W_ = 480. * R.width / R.height;
    auto pic = [&](const Pic& q, double x, double y) { R.picture(q.tex, x, y, q.w, q.h, 0, 0, 1, 1); };
    pic(icon_, 10, 5);
    R.picture(meter_.tex, 32, 8, 110, 18, 0, 0, 110. / meter_.w, 18. / meter_.h);
    auto bar = [&](double n, uint32_t a, uint32_t b) { R.rect(37, 11, n, 6, rgb(a), rgb(b)); R.rect(37, 17, n, 6, rgb(b), rgb(a)); };
    bar(100, 0x5e0008, 0xa80f1c); bar(clampd(std::ceil(p.hp / p.maxHp * 100), 0, 100), 0x2b5c04, 0x58a010);
    char score[32];
    SDL_snprintf(score, sizeof score, "%09d", std::max(0, sim->score));
    text(score, W_ / 2, 2, .5);
    struct { const Pic& i; double y, ty; int n; } rows[3] = {{raft_, 30, 36, sim->aboard}, {flag_, 57, 63, sim->rescued}, {ship_, 91, 89, std::max(0, sim->lives)}};
    for (auto& r : rows) { pic(r.i, W_ - 30 - r.i.w, r.y); text("x " + std::to_string(r.n), W_ - 28, r.ty); }
    if (msgLeft_ > 0 && screen == Screen::None) text(msg_, W_ / 2, 436, .5);
    if (screen != Screen::None) drawPanel();
    R.end2D();
}
void Game::drawPanel() {
    const double line = font_.height + 1, width = 430, pad = 18;
    std::vector<std::string> body;
    std::string title;
    std::vector<std::pair<const char*, const char*>> help;
    if (screen != Screen::End) help = {{"Arrow keys", "Steer and set throttle"}, {"Shift + Up, Down", "Full ahead, all stop"}, {"W, A, S, D", "Fire forward, left, back, right"}, {"M, F, Esc", "Map, full screen, pause"}, {"+, -", "Zoom"}};
    if (screen == Screen::Brief) { title = "Mission briefing"; body = wrapText(mission.briefing, width - 2 * pad); }
    if (screen == Screen::Pause) title = "Paused";
    if (screen == Screen::End) {
        title = sim->state == State::Won ? "Mission complete" : "Mission failed";
        body = {"Rafts rescued: " + std::to_string(sim->rescued), "Score: " + std::to_string(sim->score), "Time: " + std::to_string(int(sim->time / 1000)) + " s"};
    }
    double h = pad * 2 + line * 1.5 + line * double(body.size()) + (help.empty() ? 0 : line * (double(help.size()) + .5)) + line * 1.7 + 6;
    double x = (W_ - width) / 2, y = std::max(4., (480 - h) / 2);
    R.rect(0, 0, W_, 480, rgb(0, .35f), rgb(0, .35f));
    R.rect(x - 2, y - 2, width + 4, h + 4, rgb(0xf3efe2), rgb(0xf3efe2)); R.rect(x, y, width, h, rgb(0x12222e), rgb(0x0d1a24));
    double ty = y + pad;
    text(title, W_ / 2, ty, .5, rgb(0xf0b93a)); ty += line * 1.5;
    for (auto& l : body) { text(l, x + pad, ty); ty += line; }
    if (!help.empty()) { ty += line * .5; for (auto& [k, v] : help) { text(k, x + pad, ty, 0, rgb(0xf0b93a)); text(v, x + pad + 150, ty); ty += line; } }
    auto b = buttons();
    double bw = 118, gap = 12, bx = (W_ - (bw * double(b.size()) + gap * double(b.size() - 1))) / 2, by = y + h - pad - line * 1.4;
    buttonAt_.clear();
    for (size_t i = 0; i < b.size(); i++, bx += bw + gap) {
        bool on = int(i) == sel_;
        buttonAt_.push_back({bx, by, bw, line * 1.4});
        R.rect(bx, by, bw, line * 1.4, rgb(on ? 0xc98a12 : 0x2c4454), rgb(on ? 0x9a640a : 0x20333f));
        text(b[i], bx + bw / 2, by + line * .2, .5);
    }
}
