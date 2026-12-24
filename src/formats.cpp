#include "formats.h"
#include <SDL3/SDL.h>
#include <set>

// The terrain files store tile numbers. This is the order of the tile models they stand for.
const char* const TILE_NAMES[45] = {
    "Deep", "Medium", "Shallow", "Grass", "Trees", "Deep-Medium-Water-Diagonal-2", "Deep-Medium-Water-Diagonal",
    "Deep-Medium-Water-Straight", "Deep-Shallow-Water-Diagonal-2", "Deep-Shallow-Water-Diagonal",
    "Deep-Shallow-Water-Straight", "Medium-Shallow-Water-Diagonal-2", "Medium-Shallow-Water-Diagonal",
    "Medium-Shallow-Water-Straight", "Deep-Medium-Cliffs-Grass", "Deep-Medium-Cliffs-Trees",
    "Medium-Shallow-Cliffs-Grass", "Medium-Shallow-Cliffs-Trees", "Deep-Cliffs-Grass-Corner",
    "Deep-Cliffs-Grass-Diagonal", "Deep-Cliffs-Grass-Straight", "Deep-Cliffs-Grass-Trees-Diagonal",
    "Deep-Cliffs-Grass-Trees-Straight", "Deep-Cliffs-Trees-Corner", "Deep-Cliffs-Trees-Diagonal",
    "Deep-Cliffs-Trees-Straight", "Medium-Cliffs-Grass-Corner", "Medium-Cliffs-Grass-Diagonal",
    "Medium-Cliffs-Grass-Straight", "Medium-Cliffs-Grass-Trees-Diagonal", "Medium-Cliffs-Grass-Trees-Straight",
    "Medium-Cliffs-Trees-Corner", "Medium-Cliffs-Trees-Diagonal", "Medium-Cliffs-Trees-Straight",
    "Shallow-Cliffs-Grass-Corner", "Shallow-Cliffs-Grass-Diagonal", "Shallow-Cliffs-Grass-Straight",
    "Shallow-Cliffs-Grass-Trees-Diagonal", "Shallow-Cliffs-Grass-Trees-Straight", "Shallow-Cliffs-Trees-Corner",
    "Shallow-Cliffs-Trees-Diagonal", "Shallow-Cliffs-Trees-Straight", "Grass-Trees-Corner",
    "Grass-Trees-Diagonal", "Grass-Trees-Straight",
};

// ---- archives ----
static bool readFile(const std::string& path, Bytes& out) {
    size_t n = 0;
    void* p = SDL_LoadFile(path.c_str(), &n);
    if (!p) return false;
    out.assign(static_cast<uint8_t*>(p), static_cast<uint8_t*>(p) + n);
    SDL_free(p);
    return true;
}

bool Archives::open(const std::string& folder) {
    data_.clear();
    int n = 0;
    char** list = SDL_GlobDirectory(folder.c_str(), "*.mgf", SDL_GLOB_CASEINSENSITIVE, &n);
    for (int i = 0; i < n; i++) {
        Bytes b;
        if (!readFile(folder + "/" + list[i], b)) continue;
        View d(b);
        if (d.size() < 24 || std::memcmp(d.at(0, 4), "MGFs", 4) != 0) continue;
        std::string key = lower(list[i]);
        key = key.substr(0, key.size() - 4);
        try {
            uint32_t count = d.u32(12), dir = d.u32(20);
            for (uint32_t k = 0; k < count; k++) {
                size_t e = size_t(dir) + 16 * size_t(k);
                View body = d.sub(d.u32(e + 12), d.u32(e + 4));
                const uint8_t* p = body.at(0, body.size());
                data_[key][lower(d.text(d.u32(e)))] = Bytes(p, p + body.size());
            }
        } catch (const std::exception& x) { SDL_Log("%s: %s", list[i], x.what()); }
    }
    SDL_free(list);
    for (const char* k : {"objects", "maps", "data", "ai"}) if (!data_.count(k)) return false;
    return true;
}
const std::map<std::string, Bytes>& Archives::files(const std::string& archive) const {
    static const std::map<std::string, Bytes> none;
    auto i = data_.find(archive);
    return i == data_.end() ? none : i->second;
}
const Bytes* Archives::find(const std::string& archive, const std::string& name) const {
    auto& f = files(archive);
    auto i = f.find(lower(name));
    return i == f.end() ? nullptr : &i->second;
}

// ---- models ----
// The game's own compression: literal runs, repeated bytes and copies from a 16 KB ring
static Bytes unpack(View d, size_t& p, size_t n) {
    Bytes w(0x4000), out;
    out.reserve(n);
    size_t wp = 0;
    auto put = [&](uint8_t v) { need(out.size() < n, "picture is too long"); out.push_back(v); w[wp] = v; wp = (wp + 1) & 0x3fff; };
    while (out.size() < n) {
        uint8_t b = d.u8(p++);
        size_t low = b & 63;
        switch (b >> 6) {
        case 3: for (size_t i = 0; i < low; i++) put(d.u8(p++)); break;
        case 1: { uint8_t v = d.u8(p++); for (size_t i = 0; i < low; i++) put(v); break; }
        case 2: { size_t k = low << 8 | d.u8(p); uint8_t v = d.u8(p + 1); p += 2; for (size_t i = 0; i < k; i++) put(v); break; }
        default: { size_t from = low << 8 | d.u8(p), k = d.u8(p + 1); p += 2; for (size_t i = 0; i < k; i++) put(w[(from + i) & 0x3fff]); }
        }
    }
    return out;
}

namespace {
enum { PIVOT = 0x800, FRAME = 0x40 };                                                          // part flags
enum { WRAP = 0x40, FLAT = 0x200, TEXTURED = 0x400, ALPHABLEND = 0x800, KEYED = 0x1000, ADDITIVE = 0x10000 };  // material flags
struct Part {
    std::string name;
    uint32_t flags, kind;
    std::array<float, 3> pivot;
    std::vector<std::array<float, 3>> pos, nrm;
    std::vector<std::array<float, 2>> uv;
    std::vector<uint32_t> idx, uvi, mat;
    bool sameShape(const Part& o) const { return idx == o.idx && uvi == o.uvi && mat == o.mat && uv == o.uv && pos.size() == o.pos.size(); }
};
}

static std::vector<PrimData> meshes(const std::vector<Part>& frames, const std::vector<MaterialData>& mats) {
    const Part& q = frames[0];
    std::vector<PrimData> out;
    for (uint32_t mi : std::set<uint32_t>(q.mat.begin(), q.mat.end())) {
        PrimData r;
        r.mat = int(mi);
        std::map<std::pair<uint32_t, int64_t>, uint32_t> seen;
        std::vector<std::pair<uint32_t, int64_t>> corners;
        for (size_t f = 0; f < q.mat.size(); f++) {
            if (q.mat[f] != mi) continue;
            for (size_t c = 3 * f; c < 3 * f + 3; c++) {
                std::pair<uint32_t, int64_t> k{q.idx[c], q.uvi.empty() ? -1 : int64_t(q.uvi[c])};
                auto i = seen.emplace(k, uint32_t(corners.size()));
                if (i.second) corners.push_back(k);
                r.idx.push_back(i.first->second);
            }
        }
        const Image& im = mats[mi].image;
        for (auto& [a, b] : corners) {
            r.pos.insert(r.pos.end(), {q.pos[a][0], q.pos[a][1], -q.pos[a][2]});
            r.nrm.insert(r.nrm.end(), {q.nrm[a][0], q.nrm[a][1], -q.nrm[a][2]});
            if (im.w && b >= 0)     // texels as 16.16 fixed point, kept in a float
                r.uv.insert(r.uv.end(), {float(double(q.uv[b][0]) / 65536 / im.w), float(double(q.uv[b][1]) / 65536 / im.h)});
        }
        for (size_t k = 1; k < frames.size(); k++) {
            std::vector<float> m;
            for (auto& [a, b] : corners) for (int i = 0; i < 3; i++) m.push_back((frames[k].pos[a][i] - q.pos[a][i]) * (i == 2 ? -1 : 1));
            r.morph.push_back(std::move(m));
        }
        out.push_back(std::move(r));
    }
    return out;
}

ModelData readModel(const std::string& name, View d) {
    need(d.u32(0) == 4 && d.u32(4) == 960, "not a model");
    uint32_t n = d.u32(0x10c), m = d.u32(0x110);
    size_t p = 0x200 + 256 * size_t(n);
    d.at(0, p);
    std::vector<Part> parts(n);
    for (uint32_t k = 0; k < n; k++) {
        Part& q = parts[k];
        size_t b = 0x200 + 256 * size_t(k), nf = d.u32(b + 0x30), nv = d.u32(b + 0x34), nt = d.u32(b + 0x38);
        size_t fo = d.u32(b + 0x44), vo = d.u32(b + 0x48), io = d.u32(b + 0x4c), to = d.u32(b + 0x50), ti = d.u32(b + 0x54);
        need(fo == p && vo == p + 64 * nf && io == vo + 64 * nv, "unexpected part layout");
        p = io + 12 * nf;
        if (nt) { need(to == p && ti == p + 8 * nt, "unexpected texture layout"); p = ti + 12 * nf; }
        d.at(0, p);
        q.name = d.text(b + 2, 0x2e); q.flags = d.u32(b + 0xa4); q.kind = d.u32(b + 0xbc);
        for (int i = 0; i < 3; i++) q.pivot[i] = d.f32(b + 0xd0 + 4 * i);
        for (size_t i = 0; i < nv; i++) {
            q.pos.push_back({d.f32(vo + 64 * i), d.f32(vo + 64 * i + 4), d.f32(vo + 64 * i + 8)});
            q.nrm.push_back({d.f32(vo + 64 * i + 48), d.f32(vo + 64 * i + 52), d.f32(vo + 64 * i + 56)});
        }
        for (size_t i = 0; i < nt; i++) q.uv.push_back({d.f32(to + 8 * i), d.f32(to + 8 * i + 4)});
        for (size_t i = 0; i < 3 * nf; i++) {
            q.idx.push_back(d.u32(io + 4 * i)); need(q.idx.back() < nv, "vertex number");
            if (nt) { q.uvi.push_back(d.u32(ti + 4 * i)); need(q.uvi.back() < nt, "texture point number"); }
        }
        for (size_t i = 0; i < nf; i++) { q.mat.push_back(d.u32(fo + 64 * i + 8)); need(q.mat.back() < m, "material number"); }
    }
    p += 65536;                     // shading table of the original's software renderer
    ModelData out;
    out.name = name;
    for (uint32_t k = 0; k < m; k++) {
        MaterialData t;
        uint32_t fl = t.flags = d.u32(p), col = d.u32(p + 4);
        p += 16;
        t.wrap = fl & WRAP;
        t.blend = fl & ADDITIVE ? Blend::Additive : fl & ALPHABLEND ? Blend::Alpha : fl & KEYED ? Blend::Key : Blend::Opaque;
        if (fl & TEXTURED) {
            need(std::memcmp(d.at(p, 4), "lz77", 4) == 0, "not a texture");
            uint32_t w = d.u32(p + 4), h = d.u32(p + 8);
            need(d.u32(p + 12) == 1 && d.u32(p + 16) == w && d.u32(p + 24) & 8 && w && h && w <= 4096 && h <= 4096, "unexpected texture type");
            p += 64;
            uint32_t count = d.u16(p + 2);
            const uint8_t* pal = d.at(p + 8, 768);
            p += 0x408;
            Bytes px = unpack(d, p, size_t(w) * h);
            uint8_t lut[256][4];
            for (int i = 0; i < 256; i++) {
                int c[3] = {pal[3 * i], pal[3 * i + 1], pal[3 * i + 2]}, a = 255;
                if (fl & KEYED && i == 0) c[0] = c[1] = c[2] = a = 0;
                else if (fl & ADDITIVE) { a = std::max({c[0], c[1], c[2]}); for (int& v : c) v = a ? v * 255 / a : 0; }
                for (int j = 0; j < 3; j++) lut[i][j] = uint8_t(c[j]);
                lut[i][3] = uint8_t(a);
            }
            t.image.w = int(w); t.image.h = int(h);
            t.image.rgba.reserve(px.size() * 4);
            for (uint8_t v : px) { need(v < count, "colour number"); t.image.rgba.insert(t.image.rgba.end(), lut[v], lut[v] + 4); }
        } else if (fl & FLAT) t.col = {float(col >> 16 & 255) / 255, float(col >> 8 & 255) / 255, float(col & 255) / 255, 1};
        uint64_t h = 1469598103934665603ull;
        auto mix = [&](uint64_t v) { h = (h ^ v) * 1099511628211ull; };
        mix(fl); mix(col); mix(uint64_t(t.image.w));
        for (uint8_t v : t.image.rgba) mix(v);
        t.key = h;
        out.mats.push_back(std::move(t));
    }
    need(d.size() == p + (d.u32(0x184) & 8 ? 64 : 0), "unexpected end of model");

    bool anim = n > 1, same = true;
    for (Part& q : parts) { anim = anim && q.flags & FRAME; same = same && q.sameShape(parts[0]); }
    if (anim && same) {
        NodeData nd;
        nd.name = parts[0].name;
        nd.prims = meshes(parts, out.mats);
        out.nodes.push_back(std::move(nd));
    } else for (Part& q : parts) {
        NodeData nd;
        nd.name = q.name; nd.kind = q.kind;
        if (q.flags & PIVOT) nd.t = {q.pivot[0], q.pivot[1], -q.pivot[2]};
        if (!q.mat.empty()) nd.prims = meshes({q}, out.mats);
        out.nodes.push_back(std::move(nd));
    }
    out.swap = anim && !same;
    out.flip = out.mats.size() > 1 && std::all_of(out.mats.begin(), out.mats.end(), [](const MaterialData& t) { return t.flags & 0x20; });
    for (NodeData& nd : out.nodes) for (PrimData& r : nd.prims) for (size_t i = 0; i < r.pos.size(); i++) {
        double v = double(r.pos[i]) + nd.t[i % 3];
        out.lo[i % 3] = std::min(out.lo[i % 3], v); out.hi[i % 3] = std::max(out.hi[i % 3], v);
    }
    if (!out.nodes.empty() && !out.nodes[0].prims.empty()) {
        auto& v = out.nodes[0].prims[0].pos;
        out.deck = -1e9;
        for (size_t i = 1; i < v.size(); i += 3) out.deck = std::max(out.deck, double(v[i]));
    }
    return out;
}

// ---- missions ----
static std::vector<std::pair<uint32_t, View>> records(View d, uint32_t* climate = nullptr) {
    uint32_t hs = d.u32(4), size = d.u32(16), count = d.u32(20);
    need(d.u32(0) == 0 && d.u32(8) == 0xabcdef63 && d.u32(12) == 0x10000000 && size == d.size(), "not a mission file");
    if (climate) *climate = hs >= 40 ? d.u32(44) : 0;
    std::vector<std::pair<uint32_t, View>> r;
    size_t p = 8 + size_t(hs);
    while (p < size) { uint32_t n = d.u32(p + 4); r.push_back({d.u32(p), d.sub(p + 8, n)}); p += 8 + size_t(n); }
    need(p == size && r.size() == count, "unexpected mission records");
    return r;
}
static Pair two(View b, size_t o = 0) { return {b.f32(o), b.f32(o + 4)}; }
static void field(ObjectData& o, uint32_t t, View b) {
    switch (t) {
    case 2: o.area = two(b); break;
    case 3: o.order = b.i32(0); break;
    case 4: o.area = two(b); o.script = lower(b.text(8)); break;
    case 5: o.kind = b.i32(0); o.side = b.i32(4); o.health = b.u32(8); o.flags = b.u32(12); o.model = b.text(16); break;
    case 6: o.heading = b.f32(0); break;
    case 7: o.wreck = b.text(0); break;
    case 8: o.main = Weapon{b.f32(0), b.f32(4), b.f32(8), double(b.i32(16)), double(b.i32(24))}; break;
    case 10: o.size = two(b); break;
    case 12: o.radii = two(b); o.accel = b.f32(8); o.turnRate = b.f32(12); o.maxSpeed = b.i32(20); break;
    case 13: o.scriptGroup = b.i32(0); o.script = lower(b.text(4)); break;
    case 9: case 11: case 15: case 16: break;                       // second weapon, reveal, unknown, handling: not used yet
    default: throw std::runtime_error("unknown mission record");
    }
}

Templates readTemplates(const Archives& a) {
    Templates out;
    const char* names[4] = {"bshipwaypoint.gmb", "bshipship.gmb", "bshipstatic.gmb", "bshiptrigger.gmb"};
    for (int k = 0; k < 4; k++) {
        const Bytes* f = a.find("maps", names[k]);
        need(f, "an object list is missing from Maps.mgf");
        ObjectData* cur = nullptr;
        for (auto& [t, b] : records(*f)) {
            if (t == 14) { cur = &out[k][b.i32(0)]; *cur = {}; }
            else { need(cur, "object list starts without an object"); field(*cur, t, b); }
        }
    }
    return out;
}

static Script readScript(View d) {
    need(d.u32(0) == 0x2498affe && d.u32(4) == 2, "not a script");
    uint32_t n = d.u32(12);
    size_t p = 24;
    Script out;
    for (uint32_t i = 0; i < n; i++) {
        ScriptLine s;
        s.op = d.text(p);
        p += s.op.size() + 1;
        s.a = d.i32(p); s.b = d.i32(p + 4); s.yes = d.i32(p + 8); s.no = d.i32(p + 12);
        p += 16;
        need(s.yes >= -1 && s.no >= -1 && s.yes < int(n) && s.no < int(n), "script link");
        out.push_back(std::move(s));
    }
    return out;
}
std::map<std::string, Script> readScripts(const Archives& a) {
    std::map<std::string, Script> out;
    for (auto& [n, b] : a.files("ai")) if (endsWith(n, ".gle")) out[n.substr(0, n.size() - 4)] = readScript(b);
    return out;
}

static std::vector<uint16_t> readTerrain(View d) {
    int w = d.i16(16), h = d.i16(18);
    size_t off = d.u32(0x418);
    need(d.u32(4) == 0xff5432dd && d.u32(0) == d.size() && w == 64 && h == 64 && d.size() == off + 8 * 64 * 64, "not a terrain file");
    std::vector<uint16_t> c;
    for (size_t i = 0; i < 64 * 64; i++) { uint32_t v = d.u32(off + 8 * i); need(!(v & ~0x7fffu) && (v & 0xfff) < 45, "terrain tile number"); c.push_back(uint16_t(v)); }
    return c;
}
static std::vector<std::string> readText(View d) {
    std::vector<std::string> out;
    uint32_t n = d.u32(4), off = d.u32(8);
    for (uint32_t i = 0; i < n; i++) out.push_back(d.text(4 + size_t(d.u32(4 + size_t(off) + 8 * size_t(i) + 4))));
    return out;
}
static std::map<std::string, std::map<std::string, double>> readTuning(const Bytes& b) {
    std::map<std::string, std::map<std::string, double>> out;
    std::string s(b.begin(), b.end()), section;
    for (size_t p = 0; p < s.size();) {
        size_t e = std::min(s.find('\n', p), s.size());
        std::string l = s.substr(p, e - p);
        p = e + 1;
        size_t q = l.find('=');
        if (l[0] == '[' && l.rfind(']') != std::string::npos) section = l.substr(1, l.rfind(']') - 1);
        else if (q != std::string::npos && q) {
            std::string k = l.substr(0, l.find_first_of(" \t=")), v = l.substr(q + 1);
            size_t a = v.find_first_not_of(" \t\r");
            if (a == std::string::npos) continue;
            v = v.substr(a, v.find_first_of(" \t\r", a) - a);
            char* end;
            double x = SDL_strtod(v.c_str(), &end);
            if (!*end) out[section][k] = x;
        }
    }
    return out;
}

Mission readMission(const Archives& a, const Templates& T, const std::string& name) {
    const Bytes* f = a.find("maps", name + ".gmb");
    need(f, "there is no such mission");
    Mission m;
    m.name = name;
    uint32_t climate = 0;
    for (auto& [t, b] : records(*f, &climate)) {
        if (t == 1) {
            uint32_t cls = b.u32(12);
            need(cls < 4, "object class");
            auto i = T[cls].find(b.i32(16));
            ObjectData o = i == T[cls].end() ? ObjectData{} : i->second;
            o.cls = int(cls); o.type = b.i32(16); o.group = b.i32(20); o.id = b.i32(24);
            o.pos = {b.f32(0), b.f32(4), b.f32(8)};
            m.objects.push_back(std::move(o));
        } else { need(!m.objects.empty(), "mission starts without an object"); field(m.objects.back(), t, b); }
    }
    need(climate < 3, "climate");
    const char* prefix[3] = {"Tr", "Ar", "Te"};
    m.prefix = prefix[climate];
    const Bytes* g = a.find("maps", name + ".geo");
    if (!g) g = a.find("maps", name.substr(0, 5) + "-00.geo");
    need(g, "the mission has no terrain");
    m.cells = readTerrain(*g);
    const Bytes* t = a.find("data", "TD" + name + ".ini");
    if (!t) t = a.find("data", "TDmsn00-00.ini");
    if (t) m.tuning = readTuning(*t);
    if (const Bytes* x = a.find("english", name.substr(0, 5) + ".mgText")) for (auto& l : readText(*x)) m.briefing += l + "\n";
    return m;
}
std::vector<std::string> missionNames(const Archives& a) {
    std::vector<std::string> out;
    for (auto& [n, b] : a.files("maps")) if (n.rfind("msn", 0) == 0 && endsWith(n, ".gmb")) out.push_back(n.substr(0, n.size() - 4));
    return out;
}

// ---- sprites, fonts and sounds ----
namespace { struct Span { int y, x; const uint8_t* px; int n; const uint8_t* alpha; }; }

// old: a variant without the first header words, used inside three fonts
static Sheet sprite(View d, int cols, int pad, bool old) {
    size_t size = d.u32(0), base = old ? 16 : 28;
    if (!old) need(d.u32(4) == 0x7851DE34, "not a sprite");
    uint32_t flags = d.u32(old ? 4 : 12);
    int w = d.u16(base), h = d.u16(base + 2), n = d.u16(base + 6);
    size_t dir = d.u32(base + 12), p = dir + 12 * size_t(n);
    need(w > 0 && h > 0 && n > 0 && w <= 4096 && h <= 4096, "sprite size");
    std::vector<std::vector<Span>> frames(n);
    for (int i = 0; i < n; i++) {
        size_t po = d.u32(dir + 12 * size_t(i) + 4); int32_t ao = d.i32(dir + 12 * size_t(i) + 8);
        need(po == p, "unexpected sprite layout");
        int y = 0;
        while (y < h) {
            int v = d.u16(p); p += 2;
            if (v == 0xFFFF) y++;
            else if (v == 0xFFFE) { y += d.u16(p); p += 2; }
            else {
                int c = d.u16(p); p += 2;
                need(c && v + c <= w, "sprite row");
                frames[i].push_back({y++, v, d.at(p, c), c, nullptr});
                p += size_t(c + (c & 1));
            }
        }
        need(y == h, "sprite height");
        if (ao > 0) {
            need(size_t(ao) == p, "unexpected sprite transparency");
            for (Span& s : frames[i]) { s.alpha = d.at(p, s.n); p += size_t(s.n + (s.n & 1)); }
        }
    }
    need(p == size && flags & 1, "unexpected end of sprite");
    size_t len = d.u32(size), skip = old ? 4 : 8;
    need(len == d.size() - size - 4 && len >= skip, "sprite palette");
    size_t colours = (len - skip) / 3;
    const uint8_t* pal = d.at(size + 4 + skip, colours * 3);

    Sheet s;
    s.w = w; s.h = h; s.frames = n; s.cols = std::min(cols, n); s.pad = pad;
    int cw = w + 2 * pad, ch = h + 2 * pad;
    s.image.w = s.cols * cw; s.image.h = (n + s.cols - 1) / s.cols * ch;
    s.image.rgba.assign(size_t(s.image.w) * s.image.h * 4, 0);
    for (int i = 0; i < n; i++) for (const Span& r : frames[i]) for (int k = 0; k < r.n; k++) {
        need(r.px[k] < colours, "sprite colour");
        int a = r.alpha ? r.alpha[k] : r.px[k] ? 255 : 0;           // without transparency data, colour 0 is empty
        uint8_t* o = &s.image.rgba[(size_t(i / s.cols * ch + pad + r.y) * s.image.w + size_t(i % s.cols * cw + pad + r.x + k)) * 4];
        for (int j = 0; j < 3; j++) o[j] = uint8_t((pal[3 * r.px[k] + j] * a + 127) / 255);  // premultiplied, so that edges blend cleanly
        o[3] = uint8_t(a);
    }
    return s;
}
Sheet readSprite(View d, int cols, int pad) { return sprite(d, cols, pad, false); }

Font readFont(View d) {
    bool old = d.u32(4) != 0x29DE4A12;
    size_t b = old ? 4 : 12;
    Font f;
    f.first = d.u16(b + 8); f.height = d.u16(b + 14);
    int count = d.u16(b + 12);
    size_t mo = d.u32(b + 16), so = d.u32(b + 20);
    need(mo == b + 24 && so == mo + 4 * size_t(count), "unexpected font layout");
    for (int i = 0; i < count; i++) f.metrics.push_back({d.i16(mo + 4 * i), d.i16(mo + 4 * i + 2)});
    f.glyphs = sprite(d.sub(so, d.size() - so), 16, 1, old);
    need(f.glyphs.frames == count, "font letters");
    return f;
}
Sound readSound(View d) {
    Sound s;
    size_t size = d.u32(12);
    s.rate = d.i32(16); s.channels = d.i32(20); s.bits = d.i32(24) & 0xffff;
    need(size <= d.size() && s.rate > 0 && (s.channels == 1 || s.channels == 2) && (s.bits == 8 || s.bits == 16), "not a sound");
    const uint8_t* p = d.at(d.size() - size, size);
    s.pcm.assign(p, p + size);
    return s;
}

int checkAll(const Archives& a) {
    int bad = 0;
    std::map<std::string, int> ok;
    auto run = [&](const char* kind, const std::string& name, auto f) {
        try { f(); ok[kind]++; } catch (const std::exception& e) { bad++; SDL_Log("FAIL %s: %s", name.c_str(), e.what()); }
    };
    for (auto& [n, b] : a.files("objects")) if (endsWith(n, ".npf")) run("models", n, [&, &b = b, &n = n] { readModel(n, b); });
    for (auto& [n, b] : a.files("sprites")) if (endsWith(n, ".mgs")) run("sprites", n, [&, &b = b] { readSprite(b); });
    for (auto& [n, b] : a.files("fonts")) if (endsWith(n, ".mgfont")) run("fonts", n, [&, &b = b] { readFont(b); });
    for (auto& [n, b] : a.files("sounds")) if (endsWith(n, ".mgsnd")) run("sounds", n, [&, &b = b] { readSound(b); });
    run("scripts", "scripts", [&] { ok["scripts"] += int(readScripts(a).size()) - 1; });
    Templates T;
    run("object lists", "object lists", [&] { T = readTemplates(a); });
    for (auto& n : missionNames(a)) run("missions", n, [&] { readMission(a, T, n); });
    for (auto& [k, v] : ok) SDL_Log("%s: %d read", k.c_str(), v);
    return bad;
}
