// Readers for the original game's files. See docs/FORMATS.md for the layouts.
#pragma once
#include "common.h"
#include <map>
#include <optional>

// ---- .mgf archives ----
class Archives {
public:
    // Reads every archive in the game folder. False if this is not the game folder.
    bool open(const std::string& folder);
    const Bytes* find(const std::string& archive, const std::string& name) const;   // upper and lower case are the same
    const std::map<std::string, Bytes>& files(const std::string& archive) const;
    const std::map<std::string, std::map<std::string, Bytes>>& all() const { return data_; }
private:
    std::map<std::string, std::map<std::string, Bytes>> data_;
};

// ---- .npf models, converted to right-handed coordinates (Z negated) ----
enum class Blend { Opaque, Key, Alpha, Additive };
struct Image { int w = 0, h = 0; Bytes rgba; };
struct MaterialData { uint32_t flags = 0; Blend blend = Blend::Opaque; std::array<float, 4> col{1, 1, 1, 1}; bool wrap = false; Image image; uint64_t key = 0; };
struct PrimData { int mat = 0; std::vector<float> pos, nrm, uv; std::vector<uint32_t> idx; std::vector<std::vector<float>> morph; };
struct NodeData { std::string name; std::array<float, 3> t{}; uint32_t kind = 0; std::vector<PrimData> prims; };
struct ModelData {
    std::string name;
    std::vector<NodeData> nodes;
    std::vector<MaterialData> mats;
    std::array<double, 3> lo{1e9, 1e9, 1e9}, hi{-1e9, -1e9, -1e9};
    double deck = 0;                // top of the first part: where flags stand
    bool swap = false, flip = false; // one part per frame; one picture per frame
};
ModelData readModel(const std::string& name, View d);

// ---- missions ----
struct Weapon { double velocity = 0, sideRange = 0, frontRange = 0, reload = 0, damage = 0; };
using Pair = std::array<double, 2>;
struct ObjectData {
    int cls = 0, type = 0, group = 0, id = 0, kind = -1, side = -1, order = 0, scriptGroup = -1;
    uint32_t flags = 0;
    double health = 0, heading = 0, accel = 0, turnRate = 0, maxSpeed = 0;
    std::array<double, 3> pos{};
    std::string model, wreck, script;
    std::optional<Weapon> main;
    std::optional<Pair> area, radii, size;
};
struct ScriptLine { std::string op; int a, b, yes, no; };
using Script = std::vector<ScriptLine>;
using Templates = std::array<std::map<int, ObjectData>, 4>;    // waypoints, ships, statics, triggers
struct Mission {
    std::string name, prefix;       // prefix: Tr tropical, Ar arctic, Te temperate
    std::vector<ObjectData> objects;
    std::vector<uint16_t> cells;    // 64 x 64 terrain tiles, north row first
    std::string briefing;
    std::map<std::string, std::map<std::string, double>> tuning;
};
extern const char* const TILE_NAMES[45];
Templates readTemplates(const Archives& a);
std::map<std::string, Script> readScripts(const Archives& a);
Mission readMission(const Archives& a, const Templates& t, const std::string& name);
std::vector<std::string> missionNames(const Archives& a);

// ---- sprites, fonts, sounds ----
struct Sheet { int w = 0, h = 0, frames = 0; Image image; int cols = 1, pad = 0; };  // cells of w x h, pad empty pixels around each
Sheet readSprite(View d, int cols = 8, int pad = 0);
struct Font { int first = 0; std::vector<std::array<int, 2>> metrics; int height = 0; Sheet glyphs; };  // metrics: advance, x offset
Font readFont(View d);
struct Sound { int rate = 0, channels = 0, bits = 0; Bytes pcm; };
Sound readSound(View d);

// Reads every file of the game and reports what fails. Returns the number of failures.
int checkAll(const Archives& a);
