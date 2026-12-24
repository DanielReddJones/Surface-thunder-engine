// Small helpers shared by every part of the engine.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>

using Bytes = std::vector<uint8_t>;

constexpr double PI = 3.14159265358979323846;
constexpr double D2R = PI / 180;

inline double clampd(double v, double a, double b) { return v < a ? a : v > b ? b : v; }
// Angle in degrees brought into -180..180
inline double wrap(double a) { a = std::fmod(a + 180, 360); return (a < 0 ? a + 360 : a) - 180; }

inline std::string lower(std::string s) {
    for (char& c : s) if (c >= 'A' && c <= 'Z') c = char(c + 32);
    return s;
}
inline bool endsWith(const std::string& s, const std::string& e) {
    return s.size() >= e.size() && s.compare(s.size() - e.size(), e.size(), e) == 0;
}
// Model names in the game data carry a .npf ending; the engine uses them without it, in lower case
inline std::string modelKey(const std::string& s) {
    std::string k = lower(s);
    return endsWith(k, ".npf") ? k.substr(0, k.size() - 4) : k;
}

inline void need(bool ok, const char* what) { if (!ok) throw std::runtime_error(what); }

// Little-endian reads that never leave the data, however damaged the file is
class View {
public:
    View(const uint8_t* p, size_t n) : p_(p), n_(n) {}
    View(const Bytes& b) : p_(b.data()), n_(b.size()) {}
    size_t size() const { return n_; }
    const uint8_t* at(size_t o, size_t n) const {
        if (o > n_ || n > n_ - o) throw std::runtime_error("file is cut short");
        return p_ + o;
    }
    uint8_t u8(size_t o) const { return *at(o, 1); }
    uint16_t u16(size_t o) const { const uint8_t* q = at(o, 2); return uint16_t(q[0] | q[1] << 8); }
    uint32_t u32(size_t o) const { const uint8_t* q = at(o, 4); return q[0] | q[1] << 8 | q[2] << 16 | uint32_t(q[3]) << 24; }
    int16_t i16(size_t o) const { return int16_t(u16(o)); }
    int32_t i32(size_t o) const { return int32_t(u32(o)); }
    float f32(size_t o) const { uint32_t v = u32(o); float f; std::memcpy(&f, &v, 4); return f; }
    View sub(size_t o, size_t n) const { return View(at(o, n), n); }
    // Text up to the first zero byte, at most max bytes
    std::string text(size_t o, size_t max = SIZE_MAX) const {
        at(o, 0);
        size_t e = o, end = std::min(n_, max > n_ - o ? n_ : o + max);
        while (e < end && p_[e]) e++;
        return std::string(reinterpret_cast<const char*>(p_ + o), e - o);
    }
private:
    const uint8_t* p_;
    size_t n_;
};
