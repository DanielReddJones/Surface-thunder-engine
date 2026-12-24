#include "game.h"
#include <unordered_map>

static constexpr int S = 16, W = 64 * S;                 // height samples per tile side, and per map side
static constexpr int BLOCK = 16;

namespace {
struct Joined { const Model* from; int mat; double x, z; bool wet; std::vector<float> pos, nrm, uv; std::vector<uint32_t> idx; };
}

// Splits triangles that cross the water line, so that the swaying part under water cannot pull on the part above it
static void cutAtWater(Joined& P) {
    std::vector<uint32_t> out;
    std::map<std::pair<uint32_t, uint32_t>, uint32_t> made;
    auto y = [&](uint32_t i) { return double(P.pos[i * 3 + 1]); };
    auto side = [&](uint32_t i) { return std::abs(y(i)) < 1e-4 ? 0 : y(i) > 0 ? 1 : -1; };
    auto cross = [&](uint32_t a, uint32_t b) {
        if (a > b) std::swap(a, b);
        auto k = made.find({a, b});
        if (k != made.end()) return k->second;
        double t = y(a) / (y(a) - y(b));
        uint32_t n = uint32_t(P.pos.size() / 3);
        for (auto [arr, w] : {std::pair{&P.pos, 3u}, std::pair{&P.nrm, 3u}, std::pair{&P.uv, 2u}})
            for (uint32_t r = 0; r < w; r++) { float v = float((*arr)[a * w + r] * (1 - t) + (*arr)[b * w + r] * t); arr->push_back(v); }
        P.pos[n * 3 + 1] = 0;
        return made[{a, b}] = n;
    };
    for (size_t i = 0; i < P.idx.size(); i += 3) {
        uint32_t v[3] = {P.idx[i], P.idx[i + 1], P.idx[i + 2]};
        int d[3] = {side(v[0]), side(v[1]), side(v[2])};
        if (std::max({d[0], d[1], d[2]}) != 1 || std::min({d[0], d[1], d[2]}) != -1) { out.insert(out.end(), v, v + 3); continue; }
        for (int s : {1, -1}) {
            std::vector<uint32_t> poly;
            for (int j = 0; j < 3; j++) {
                int n = (j + 1) % 3;
                if (d[j] == s || d[j] == 0) poly.push_back(v[j]);
                if (d[j] * d[n] < 0) poly.push_back(cross(v[j], v[n]));
            }
            for (size_t j = 2; j < poly.size(); j++) out.insert(out.end(), {poly[0], poly[j - 1], poly[j]});
        }
    }
    P.idx = std::move(out);
}

// Tiles are joined into blocks of 4 x 4, and light directions are averaged where tiles meet. The originals differ slightly from
// tile to tile, which shows as hard edges on the dark sea bed at today's resolutions.
void Terrain::join(Renderer& R, const std::vector<Tile>& tiles) {
    std::vector<Joined> parts;
    std::unordered_map<std::string, size_t> index;
    struct Corner { size_t part, i; std::array<double, 3> n; };
    std::unordered_map<uint64_t, std::vector<Corner>> meet;
    for (const Tile& t : tiles) {
        const ModelData& m = t.m->data;
        bool moving = m.swap || m.flip;
        for (auto& n : m.nodes) for (auto& q : n.prims) moving = moving || !q.morph.empty();
        if (moving) { ground.push_back({t.x, t.z, 3, t.wet, t.m, t.M}); continue; }
        int bx = int(std::floor(t.x / BLOCK)), bz = int(std::floor(t.z / BLOCK));
        for (auto& nd : m.nodes) for (auto& q : nd.prims) {
            std::string key = std::to_string(bx) + "," + std::to_string(bz) + "," + std::to_string(m.mats[q.mat].key);
            auto at = index.emplace(key, parts.size());
            if (at.second) parts.push_back({t.m, q.mat, (bx + .5) * BLOCK, (bz + .5) * BLOCK, false, {}, {}, {}, {}});
            size_t pi = at.first->second;
            Joined& P = parts[pi];
            uint32_t base = uint32_t(P.pos.size() / 3);
            P.wet = P.wet || t.wet;
            const float* M = t.M.m;
            for (size_t i = 0; i < q.pos.size(); i += 3) {
                double x = double(q.pos[i]) + nd.t[0], y = double(q.pos[i + 1]) + nd.t[1], z = double(q.pos[i + 2]) + nd.t[2];
                std::array<double, 3> w, n;
                for (int r = 0; r < 3; r++) {
                    w[r] = M[r] * x + M[4 + r] * y + M[8 + r] * z + M[12 + r];
                    n[r] = double(M[r]) * q.nrm[i] + double(M[4 + r]) * q.nrm[i + 1] + double(M[8 + r]) * q.nrm[i + 2];
                }
                if (std::abs(std::abs(x) - 2) < .02 || std::abs(std::abs(z) - 2) < .02) {
                    uint64_t k = 0;
                    for (double v : w) k = k << 21 | uint64_t(int64_t(std::floor(v * 20 + .5)) + 1048576);
                    meet[k].push_back({pi, P.nrm.size(), n});
                }
                for (int r = 0; r < 3; r++) { P.pos.push_back(float(w[r])); P.nrm.push_back(float(n[r])); }
                P.uv.push_back(q.uv.empty() ? 0 : q.uv[i / 3 * 2]); P.uv.push_back(q.uv.empty() ? 0 : q.uv[i / 3 * 2 + 1]);
            }
            for (uint32_t j : q.idx) P.idx.push_back(base + j);
        }
    }
    for (auto& [k, g] : meet) if (g.size() > 1) for (const Corner& e : g) {
        double s[3] = {};
        for (const Corner& o : g) if (e.n[0] * o.n[0] + e.n[1] * o.n[1] + e.n[2] * o.n[2] > .6) for (int r = 0; r < 3; r++) s[r] += o.n[r];
        double l = std::sqrt(s[0] * s[0] + s[1] * s[1] + s[2] * s[2]);
        for (int r = 0; r < 3; r++) parts[e.part].nrm[e.i + r] = float(s[r] / (l > 0 ? l : 1));
    }
    for (Joined& P : parts) {
        cutAtWater(P);
        auto m = std::make_unique<Model>();
        Node n;
        n.prims.push_back(R.mesh(P.pos, P.nrm, P.uv, P.idx));
        m->nodes.push_back(std::move(n)); m->mats.push_back(P.from->mats[P.mat]);
        ground.push_back({P.x, P.z, BLOCK * .71, P.wet, m.get(), M4::trs(0, 0, 0)});
        own_.push_back(std::move(m));
    }
}

// Heights of one tile, S x S samples
static std::vector<float> profile(const ModelData& m) {
    std::vector<float> g(S * S, -9);
    for (auto& n : m.nodes) for (auto& q : n.prims) for (size_t i = 0; i < q.idx.size(); i += 3) {
        const float *a = &q.pos[q.idx[i] * 3], *b = &q.pos[q.idx[i + 1] * 3], *c = &q.pos[q.idx[i + 2] * 3];
        double x0 = a[0], z0 = a[2], x1 = b[0], z1 = b[2], x2 = c[0], z2 = c[2], d = (x1 - x0) * (z2 - z0) - (x2 - x0) * (z1 - z0);
        if (std::abs(d) < 1e-9) continue;
        for (int v = 0; v < S; v++) for (int u = 0; u < S; u++) {
            double x = (u + .5) / S * 4 - 2, z = (v + .5) / S * 4 - 2, p = ((x - x0) * (z2 - z0) - (x2 - x0) * (z - z0)) / d, r = ((x1 - x0) * (z - z0) - (x - x0) * (z1 - z0)) / d;
            if (p >= -1e-4 && r >= -1e-4 && p + r <= 1.0001) { float& o = g[size_t(v * S + u)]; o = float(std::max(double(o), a[1] * (1 - p - r) + b[1] * p + c[1] * r)); }
        }
    }
    return g;
}

Terrain::Terrain(Renderer& R, const Mission& mission, const Archives& a) : H_(size_t(W) * W, -2.f) {
    std::vector<const Model*> models;
    std::vector<std::vector<float>> heights;
    for (const char* n : TILE_NAMES) {
        models.push_back(R.load(a, mission.prefix + "-" + n));
        heights.push_back(models.back() ? profile(models.back()->data) : std::vector<float>());
    }
    std::vector<Tile> tiles;
    for (int i = 0; i < 64 * 64; i++) {
        int v = mission.cells[size_t(i)], t = v & 0xfff, r = v >> 12 & 3, f = v >> 14 & 1;
        const Model* m = models[size_t(t)];
        need(m, "a terrain tile is missing");
        double x = (i % 64 - 32) * 4 + 2, z = (31 - (i >> 6)) * 4 + 2, yaw = (f ? -r : r) * PI / 2;     // rows are stored north first (EXE 0x43A394)
        int c = int(std::lround(std::cos(yaw))), s = int(std::lround(std::sin(yaw)));
        tiles.push_back({m, x, z, m->data.lo[1] < 0, M4::trs(x, 0, -z, yaw, 0, f ? -1 : 1, 1, 1)});     // EXE 0x43BCC0
        int bx = i % 64 * S, bz = (63 - (i >> 6)) * S;
        auto sample = [](double q) { return int(clampd(std::floor((q + 2) / 4 * S), 0, S - 1)); };
        for (int w = 0; w < S; w++) for (int u = 0; u < S; u++) {
            double X = (u + .5) / S * 4 - 2, Z = -((w + .5) / S * 4 - 2), p = X * c - Z * s, q = X * s + Z * c;
            if (f) p = -p;
            H_[size_t((bz + w) * W + bx + u)] = heights[size_t(t)][size_t(sample(q) * S + sample(p))];
        }
    }
    join(R, tiles);
}
double Terrain::height(double x, double z) const {
    double i = std::floor((x + 128) * 4), j = std::floor((z + 128) * 4);
    return i < 0 || j < 0 || i >= W || j >= W ? 1 : double(H_[size_t(j) * W + size_t(i)]);
}
