// Game rules. World is the original's: +X east, +Z north, angles in degrees
// anticlockwise from +X. No drawing here, so it can run without a screen.
#pragma once
#include "formats.h"
#include <deque>
#include <functional>
#include <set>

enum Class { WPT = 0, SHIP = 1, STATIC = 2, TRIG = 3 };
namespace Kind { enum { TRANSPORT = 5, GATE = 8, RAFT = 9, PORT = 15, PRISON = 19, WHIRLPOOL = 20, SWITCH = 21 }; }
constexpr double FIRE_ANGLE[4] = {0, -70, 180, 70};     // forward, right, back, left (EXE 0x432CEA)
constexpr double REVERSE = 1.75;                        // EXE 0x47BFE4: reverse is top speed / 1.75
constexpr double GUN_RANGE[4] = {6, 8, 6, 8};           // ShipData.ini
constexpr int MOUNT_COUNT = 8;

struct Box { double cx = 0, cz = 0, hx = 0, hz = 0; };
struct Point { double x = 0, z = 0; };

struct Obj : ObjectData {
    double x = 0, y = 0, z = 0, h = 0, hp = 0, maxHp = 0, born = 0, r = 0, roll = 0, open = 0;
    double speed = 0, want = 0, turn = 0, rudder = 0, aim = 0;
    bool alive = true, hidden = false, gone = false, moves = false, opening = false, on = false, awake = false, idle = false;
    int step = 0, bites = 0;
    double diedAt = 0, safeUntil = 0, shark = 0, whirlAt = 0, lastDrop = 0;   // shark and whirlAt: 0 = not yet
    std::array<double, MOUNT_COUNT> lastFire{};
    std::array<int, MOUNT_COUNT> dirs{};
    Box box;
    std::map<int, bool> f;                              // script flags
    Obj *target = nullptr, *wpt = nullptr, *goal = nullptr;
    std::vector<Point> path;
    double pathAt = 0, stuckAt = 0, backOff = 0;
    int pathGrid = -1;
    std::optional<Point> lastPos;
    double foamAt = 0, waveAt = 0;                      // drawing only: wake timers
};
struct Shot { double x0, z0, y0, y1, x, y, z, c, s, d, range, speed, arc, damage; int side; Obj* owner; bool done = false, seen = false; };
enum class State { Play, Leaving, Won, Lost };

// Something happened that should be heard or seen. o may be null; at is where, if hasPos
struct Event { std::string name; Obj* o = nullptr; bool hasPos = false; double x = 0, y = 0, z = 0; int crate = 0; };

struct SimSetup {
    const Mission& mission;
    const Templates& templates;
    const std::map<std::string, Script>& scripts;
    std::function<double(double, double)> height;
    std::function<double(const std::string&)> radiusOf;
    std::function<Box(const std::string&)> boxOf;
    std::function<void(const Event&)> emit;
};

class Sim {
public:
    explicit Sim(SimSetup setup, int seed = 1);
    void step(double dt);                               // milliseconds
    double height(double x, double z) const { return S.height(x, z); }
    void hurt(Obj& o, double n);
    void firePlayer(int dir);
    bool hittable(const Obj& o, int by) const;
    bool goTo(Obj& e, Point t, double dt, double reach);
    std::optional<std::vector<Point>> route(Point a, Point b, double reach);
    std::vector<Obj*> group(int g);
    double rnd();

    double time = 0, speedUp = 0;
    int rescued = 0, aboard = 0, lives = 3, score = 0;
    State state = State::Play;
    struct { double turn = 0; std::array<bool, 4> fire{}; } input;
    std::deque<Obj> objs;                               // a deque: adding objects keeps pointers valid
    Obj* player = nullptr;
    std::vector<Shot> shots;
    std::vector<Obj*> solid;
    bool ready = false;                                 // solid has been filled in
    std::set<std::string> unknown;                      // script commands that are not written yet

private:
    Obj make(const ObjectData& o);
    Obj& spawnType(int cls, int type, double x, double z);
    bool shut(const Obj& g) const { return g.kind == Kind::GATE && g.alive && g.open < .6; }
    double overlap(const Obj& e, double x, double z, double h) const;
    double gateDist(const Obj& g, double x, double z) const;
    void move(Obj& e, double dt);
    void steer(Obj& e, Point t);
    bool blockedCell(int i, int j) const;
    const std::vector<uint8_t>& grid();
    bool wet(Point a, Point b) const;
    bool clear(Point a, Point b);
    void shoot(Obj& e, double x0, double z0, double angle, double range, double damage, double speed, double arc = 0);
    bool blocks(const Obj& o, int side) const;
    bool inBox(const Obj& o, double x, double z) const;
    double lead(const Obj& e, const Obj& t, double speed) const;
    double swing(Obj& e, double a, double dt);
    bool fireAt(Obj& e, Obj& t);
    void guns(Obj& o, double dt);
    void updateShots(double dt);
    void run(Obj& o);
    void win();
    void emit(const char* n, Obj* o = nullptr);
    void emitAt(const char* n, double x, double y, double z);

    struct Release { Obj* o; int n; double at; };
    SimSetup S;
    int64_t seed_;
    int nextId_ = 1000, gridNo_ = -1;
    std::string gridKey_;
    std::vector<uint8_t> cells_;
    std::vector<Release> release_;
};

inline double dist(Point a, Point b) { return std::hypot(a.x - b.x, a.z - b.z); }
inline Point at(const Obj& o) { return {o.x, o.z}; }
inline double dist(const Obj& a, const Obj& b) { return dist(at(a), at(b)); }
bool isCrate(const Obj& o);

// Plays the mission by itself. Used to prove that it can be completed.
class Bot {
public:
    explicit Bot(Sim& s) : s(s) {}
    void step(double dt);
    std::vector<std::string> log;
private:
    struct Goal { Obj* o; double r; };
    Sim& s;
    double next_ = 0, noiseAt_ = 0, noise_ = 0;
    std::optional<Goal> goal_;
    std::string was_;
};
