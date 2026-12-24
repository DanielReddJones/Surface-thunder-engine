// OpenGL 3.3 drawing. Models are right-handed, so game Z is negated on the way in.
#pragma once
#include "formats.h"
#include <SDL3/SDL.h>
#include <SDL3/SDL_opengl.h>
#include <functional>
#include <memory>

struct M4 {
    float m[16];
    static M4 trs(double x, double y, double z, double yaw = 0, double roll = 0, double sx = 1, double sy = 1, double sz = 1, double pitch = 0);
    static M4 scaled(double x, double y, double z, double yaw, double roll, double s, double pitch = 0) { return trs(x, y, z, yaw, roll, s, s, s, pitch); }
    static M4 persp(double fov, double aspect, double n, double f);
    static M4 look(std::array<double, 3> eye, std::array<double, 3> at);
};
M4 operator*(const M4& a, const M4& b);

using V3 = std::array<float, 3>;
// How a mission looks; every number comes from its own tuning file
struct Look {
    V3 amb, ambObj, sun, dir, fog, sway, shipOff, shipCol, shipAt{}, waterCol, waterAlpha;
    double fogFrom, fogTo, deep, swaySpeed, shipRadius, waterSolid;
    double causticU, causticV; bool caustic;
};

struct Material { uint32_t flags = 0; Blend blend = Blend::Opaque; std::array<float, 4> col{1, 1, 1, 1}; GLuint tex = 0; };
struct Prim { int mat = 0; GLuint vao = 0; int count = 0; std::vector<GLuint> morph; };
struct Node { std::array<float, 3> t{}; uint32_t kind = 0; std::vector<Prim> prims; };
struct Model { ModelData data; std::vector<Node> nodes; std::vector<Material> mats; };

// Mode numbers of the shader; Auto picks by the material
enum class Mode { Auto = -1, Lit = 0, Add = 2, Water = 3, Sky = 4, SkyAdd = 5, Caustic = 6, Plain = 7 };
struct Opt {
    int frame = 0;
    double anim = 0;
    Mode mode = Mode::Auto;
    std::optional<Blend> blend;
    std::array<float, 4> tint{1, 1, 1, 1};
    GLuint tex = 0;
    std::optional<std::array<float, 4>> uv;              // scale and offset
    std::function<std::optional<M4>(const Node&)> node;  // extra turn of a part, such as a turret
};

struct Camera { double fov; std::array<double, 3> eye, at; };

class Renderer {
public:
    Renderer();                                          // needs a current OpenGL context
    GLuint texture(const Image& im, bool wrap, bool mipmaps = true);
    Prim mesh(const std::vector<float>& pos, const std::vector<float>& nrm, const std::vector<float>& uv, const std::vector<uint32_t>& idx, const std::vector<std::vector<float>>& morph = {});
    Model* load(const Archives& a, const std::string& name);    // null if the game does not have it
    Model* model(const std::string& key);
    void begin(int w, int h, const Camera& cam, const Look& L, double seconds);
    void camera(const M4& projection, const M4& view);
    void lights(bool terrain);
    void draw(const Model& m, const M4& M, const Opt& opt = {}, bool late = false);
    void water(double x, double z);
    void end();                                          // draws what was kept back: transparent parts
    void sky(bool on);                                   // no depth while drawing the sky
    void clearDepth();

    // Flat pictures and text in units of the original's 640 x 480 screen
    void begin2D(double unitsHigh = 480);
    void rect(double x, double y, double w, double h, std::array<float, 4> top, std::array<float, 4> bottom);
    void picture(GLuint tex, double x, double y, double w, double h, double u0, double v0, double u1, double v1, std::array<float, 4> col = {1, 1, 1, 1});
    void end2D();

    // Draws into a picture instead of the window
    void offscreen(int w, int h);
    bool save(const std::string& path);
    unsigned error();
    int width = 0, height = 0, calls = 0;
private:
    struct Late { const Model* m; const Prim* p; M4 M; Opt o; };
    void drawPrim(const Model& m, const Prim& p, const M4& M, const Opt& o, bool tr, Blend blend);
    void flush2D();
    GLint U(const char* n) const { return u_.at(n); }
    std::map<std::string, std::unique_ptr<Model>> models_;
    std::map<std::string, GLint> u_;
    GLuint prog_ = 0, prog2_ = 0, white_ = 0, vao2_ = 0, vbo2_ = 0, tex2_ = 0, fbo_ = 0, out_ = 0;
    float aniso_ = 0;
    Prim sheet_;
    const Look* L_ = nullptr;
    std::vector<Late> late_;
    std::vector<float> v2_;
    double w2_ = 640, h2_ = 480;
};
