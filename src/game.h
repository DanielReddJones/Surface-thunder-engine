// The window side of the game: view, instruments, menus, controls and sound.
#pragma once
#include "render.h"
#include "sim.h"
#include <memory>

// Terrain as drawn and as felt by ships
class Terrain {
public:
    struct Block { double x, z, r; bool wet; const Model* m; M4 M; };
    Terrain(Renderer& R, const Mission& mission, const Archives& a);
    double height(double x, double z) const;
    std::vector<Block> ground;
private:
    struct Tile { const Model* m; double x, z; bool wet; M4 M; };
    void join(Renderer& R, const std::vector<Tile>& tiles);
    std::vector<float> H_;
    std::vector<std::unique_ptr<Model>> own_;
};

class Audio {
public:
    ~Audio();
    void open(const Archives& a);
    void play(const std::string& name, float gain);
private:
    const Archives* a_ = nullptr;
    SDL_AudioDeviceID dev_ = 0;
    std::map<std::string, std::optional<Sound>> sounds_;
    std::vector<SDL_AudioStream*> playing_;
};

struct Settings { std::string mission = "msn00-00"; int seed = 1; double zoom = .8; bool silent = false; };

class Game {
public:
    enum class Screen { None, Brief, Pause, End };
    Game(const Archives& a, Renderer& R, const Settings& s);
    void restart();
    void key(SDL_Scancode c, bool down, bool repeat, bool shift);
    void mouse(double x, double y, bool click);          // 0..1 of the window
    void releaseKeys();
    void tick(double ms);                                // one step of the rules
    void frame(double nowMs, int w, int h);
    void onEvent(const Event& e);
    bool paused() const { return screen != Screen::None; }

    Screen screen = Screen::None;
    bool quit = false, mapBig = false, test = false;
    double top = 0, zoom;                                // top: look straight down from this height (tests)
    std::unique_ptr<Sim> sim;
    std::unique_ptr<Bot> bot;
    Mission mission;
    std::map<std::string, int> counts;
    std::array<double, 4> sinking(const Obj& o) const;   // x, z, turn, size of the ship in the whirlpool
    struct Effect { std::string m; double s, life, t, x, y, z; };
    std::vector<Effect> fx;
    struct Wake { bool wave; double x, z, h, size, grow, a, fade, life, t; };
    std::vector<Wake> wakes;
    std::array<bool, SDL_SCANCODE_COUNT> keys{};

private:
    double tune(const char* section, const char* key, double fallback) const;
    void makeLook();
    void readKeys(double dt);
    void throttle(int d, bool shift);
    void wakeStep(double dt);
    void drawObject(const Obj& o, double ms);
    void drawFlag(const Obj& o, const Model& m);
    void drawMap();
    void drawHud(double now);
    void drawPanel();
    void text(const std::string& t, double x, double y, double align = 0, std::array<float, 4> col = {1, 1, 1, 1});
    double textWidth(const std::string& t) const;
    std::vector<std::string> wrapText(const std::string& t, double width) const;
    void choose(int i);
    std::vector<std::string> buttons() const;
    void say(const std::string& t) { msg_ = t; msgLeft_ = 3500; }

    Renderer& R;
    Settings set_;
    Templates templates_;
    std::map<std::string, Script> scripts_;
    std::unique_ptr<Terrain> terrain_;
    Audio audio_;
    Look L{};
    struct { double nearDist, nearPitch, farDist, farPitch, ahead; } view_{};
    struct { bool set = false; double h = 0, x = 0, z = 0; } cam_;
    std::optional<double> last_;
    std::array<double, MOUNT_COUNT> shown_{};
    double held_ = 0, msgLeft_ = 0;
    std::string msg_;
    int sel_ = 0;
    std::vector<std::array<double, 4>> buttonAt_;
    const Model* mapPic_ = nullptr;
    Font font_;
    GLuint fontTex_ = 0, fontDark_ = 0;
    struct Pic { GLuint tex = 0; int w = 0, h = 0; } icon_, meter_, raft_, flag_, ship_;
    double W_ = 640;
};

int runTest(Game& g, Renderer& R, const std::map<std::string, std::string>& q, int w, int h);
