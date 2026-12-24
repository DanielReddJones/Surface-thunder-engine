#include "render.h"
#include <SDL3/SDL_opengl_glext.h>

// ---- OpenGL functions, fetched at start so that nothing needs linking ----
#define GL_OLD(X) X(Viewport) X(DepthMask) X(ClearColor) X(Clear) X(Enable) X(Disable) X(BlendFunc) X(DepthFunc) X(GenTextures) X(BindTexture) \
    X(TexImage2D) X(TexParameteri) X(TexParameterf) X(DrawElements) X(DrawArrays) X(GetFloatv) X(GetError) X(ReadPixels) X(PixelStorei)
#define GL_NEW(X) X(CREATESHADER, CreateShader) X(SHADERSOURCE, ShaderSource) X(COMPILESHADER, CompileShader) X(GETSHADERIV, GetShaderiv) \
    X(GETSHADERINFOLOG, GetShaderInfoLog) X(CREATEPROGRAM, CreateProgram) X(ATTACHSHADER, AttachShader) X(LINKPROGRAM, LinkProgram) \
    X(GETPROGRAMIV, GetProgramiv) X(GETPROGRAMINFOLOG, GetProgramInfoLog) X(USEPROGRAM, UseProgram) X(GETUNIFORMLOCATION, GetUniformLocation) \
    X(UNIFORM1I, Uniform1i) X(UNIFORM1F, Uniform1f) X(UNIFORM2F, Uniform2f) X(UNIFORM3FV, Uniform3fv) X(UNIFORM4F, Uniform4f) X(UNIFORMMATRIX4FV, UniformMatrix4fv) \
    X(GENERATEMIPMAP, GenerateMipmap) X(GENVERTEXARRAYS, GenVertexArrays) X(BINDVERTEXARRAY, BindVertexArray) X(GENBUFFERS, GenBuffers) X(BINDBUFFER, BindBuffer) \
    X(BUFFERDATA, BufferData) X(ENABLEVERTEXATTRIBARRAY, EnableVertexAttribArray) X(DISABLEVERTEXATTRIBARRAY, DisableVertexAttribArray) \
    X(VERTEXATTRIBPOINTER, VertexAttribPointer) X(GENFRAMEBUFFERS, GenFramebuffers) X(BINDFRAMEBUFFER, BindFramebuffer) X(GENRENDERBUFFERS, GenRenderbuffers) \
    X(BINDRENDERBUFFER, BindRenderbuffer) X(RENDERBUFFERSTORAGEMULTISAMPLE, RenderbufferStorageMultisample) X(FRAMEBUFFERRENDERBUFFER, FramebufferRenderbuffer) \
    X(BLITFRAMEBUFFER, BlitFramebuffer) X(CHECKFRAMEBUFFERSTATUS, CheckFramebufferStatus)
static struct {
#define X(n) decltype(&::gl##n) n;
    GL_OLD(X)
#undef X
#define X(t, n) PFNGL##t##PROC n;
    GL_NEW(X)
#undef X
} gl;
template <class F> static void fetch(F& f, const char* n) {
    f = reinterpret_cast<F>(SDL_GL_GetProcAddress(n));
    if (!f) throw std::runtime_error(std::string("the graphics driver has no ") + n);
}
static void fetchAll() {
#define X(n) fetch(gl.n, "gl" #n);
    GL_OLD(X)
#undef X
#define X(t, n) fetch(gl.n, "gl" #n);
    GL_NEW(X)
#undef X
}

// ---- matrices, column by column ----
M4 operator*(const M4& a, const M4& b) {
    M4 o;
    for (int c = 0; c < 4; c++) for (int r = 0; r < 4; r++) { double s = 0; for (int k = 0; k < 4; k++) s += double(a.m[k * 4 + r]) * b.m[c * 4 + k]; o.m[c * 4 + r] = float(s); }
    return o;
}
M4 M4::trs(double x, double y, double z, double yaw, double roll, double sx, double sy, double sz, double pitch) {
    float c = float(std::cos(yaw)), s = float(std::sin(yaw)), a = float(std::cos(roll)), b = float(std::sin(roll)), p = float(std::cos(pitch)), q = float(std::sin(pitch));
    float X = float(sx), Y = float(sy), Z = float(sz);
    M4 T{{c, 0, -s, 0, 0, 1, 0, 0, s, 0, c, 0, float(x), float(y), float(z), 1}}, P{{p, q, 0, 0, -q, p, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}}, R{{X, 0, 0, 0, 0, a * Y, b * Y, 0, 0, -b * Z, a * Z, 0, 0, 0, 0, 1}};
    return (pitch != 0 ? T * P : T) * R;
}
M4 M4::persp(double fov, double asp, double n, double f) {
    double t = 1 / std::tan(fov / 2);
    return {{float(t / asp), 0, 0, 0, 0, float(t), 0, 0, 0, 0, float((f + n) / (n - f)), -1, 0, 0, float(2 * f * n / (n - f)), 0}};
}
M4 M4::look(std::array<double, 3> e, std::array<double, 3> t) {
    using D3 = std::array<double, 3>;
    auto norm = [](D3 v) { double l = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); return D3{v[0] / l, v[1] / l, v[2] / l}; };
    auto cross = [](D3 a, D3 b) { return D3{a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; };
    auto dot = [](D3 a, D3 b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; };
    D3 z = norm({e[0] - t[0], e[1] - t[1], e[2] - t[2]}), x = norm(cross({0, 1, 0}, z)), y = cross(z, x);
    M4 o{};
    for (int i = 0; i < 3; i++) { o.m[i * 4] = float(x[i]); o.m[i * 4 + 1] = float(y[i]); o.m[i * 4 + 2] = float(z[i]); }
    o.m[12] = float(-dot(x, e)); o.m[13] = float(-dot(y, e)); o.m[14] = float(-dot(z, e)); o.m[15] = 1;
    return o;
}

// ---- shaders ----
// Lighting follows the original: light is worked out per vertex, clamped to full brightness, then multiplied with the texture
// (EXE 0x456450). Everything below the water line loses light with depth, by subtraction (EXE 0x41F320).
static const char* VS = R"(#version 330 core
layout(location=0) in vec3 p; layout(location=1) in vec3 n; layout(location=2) in vec2 t; layout(location=3) in vec3 m0; layout(location=4) in vec3 m1;
uniform mat4 VP, M; uniform vec2 W; uniform vec4 uvm; uniform vec3 amb, sun, sunDir, ship, shipCol, sway, focus; uniform vec2 fogR; uniform float shipR, sec;
out float skyF; out vec2 uv; out vec3 Li; out vec3 P;
void main() {
  vec4 q = M * vec4(p + m0 * W.x + m1 * W.y, 1.); vec3 N = normalize(mat3(M) * n + vec3(0., 1e-6, 0.));
  Li = amb + sun * max(0., dot(N, sunDir));
  if (shipR > 0.) { vec3 d = ship - q.xyz; float l = length(d); if (l < shipR) Li += shipCol * (1. - l / shipR) * max(0., dot(N, d / max(l, 1e-4))); }  // EXE 0x456650
  Li = min(Li, vec3(1.));
  if (q.y < -.001) { float h = sec + q.x * 1.7 + q.z * 2.3; q.x += sway.x * sin(h); q.y += sway.y * sin(h); q.z += sway.z * cos(h); }
  P = q.xyz; skyF = clamp((distance(P, focus) - fogR.x) / (fogR.y - fogR.x), 0., 1.); uv = t * uvm.xy + uvm.zw; gl_Position = VP * q;
})";
// Fog and water are measured from the point the camera looks at, not from the camera (EXE 0x45AC60, 0x41EFD0).
static const char* FS = R"(#version 330 core
in vec2 uv; in vec3 Li; in vec3 P; in float skyF; uniform sampler2D T; uniform vec4 col; uniform vec3 fog, wa, focus; uniform vec2 fogR; uniform int mode; uniform float cut, deep; out vec4 o;
void main() {
  float d = distance(P, focus), f = clamp((d - fogR.x) / (fogR.y - fogR.x), 0., 1.);
  if (mode == 3) { float a = clamp((wa.x + d / wa.y * wa.z) / 255., 0., 1.); o = vec4(mix(col.rgb * Li, fog, f), a); return; }  // EXE 0x43B290, 0x41EFD0: clear near the ship, solid further off
  if (mode == 4 || mode == 5) f = skyF;
  vec4 c = texture(T, uv); if (c.a < cut) discard; c *= col;
  if (mode == 7) { o = c; return; }
  if (mode == 6) { if (P.y > -.002) discard; o = vec4(c.rgb * c.a * (1. - f), 1.); return; }
  if (mode == 2) { o = vec4(c.rgb * c.a * (1. - f), 1.); return; }
  if (mode == 5) { o = vec4(mix(c.rgb * c.a, fog * col.a, f), 1.); return; }   // the fog colour is added a second time here, which makes the bright horizon
  if (mode == 0) { vec3 l = Li; if (P.y < 0.) l = max(vec3(0.), l - min(-P.y, deep) / deep); c.rgb *= l; }
  o = vec4(mix(c.rgb, fog, f), c.a);
})";
static const char* VS2 = R"(#version 330 core
layout(location=0) in vec2 p; layout(location=1) in vec2 t; layout(location=2) in vec4 c; out vec2 uv; out vec4 col;
void main() { uv = t; col = c; gl_Position = vec4(p, 0., 1.); })";
static const char* FS2 = R"(#version 330 core
in vec2 uv; in vec4 col; uniform sampler2D T; out vec4 o; void main() { o = texture(T, uv) * col; })";

static GLuint program(const char* vs, const char* fs) {
    GLuint pr = gl.CreateProgram();
    char log[1000] = "";
    GLint ok = 0;
    for (auto [k, s] : {std::pair{GL_VERTEX_SHADER, vs}, std::pair{GL_FRAGMENT_SHADER, fs}}) {
        GLuint h = gl.CreateShader(GLenum(k));
        gl.ShaderSource(h, 1, &s, nullptr); gl.CompileShader(h); gl.GetShaderiv(h, GL_COMPILE_STATUS, &ok);
        if (!ok) { gl.GetShaderInfoLog(h, sizeof log, nullptr, log); throw std::runtime_error(std::string("shader: ") + log); }
        gl.AttachShader(pr, h);
    }
    gl.LinkProgram(pr); gl.GetProgramiv(pr, GL_LINK_STATUS, &ok);
    if (!ok) { gl.GetProgramInfoLog(pr, sizeof log, nullptr, log); throw std::runtime_error(std::string("shader: ") + log); }
    return pr;
}

Renderer::Renderer() {
    fetchAll();
    prog_ = program(VS, FS);
    for (const char* n : {"VP", "M", "W", "uvm", "T", "col", "amb", "sun", "sunDir", "ship", "shipCol", "shipR", "sway", "sec", "fog", "fogR", "wa", "focus", "deep", "mode", "cut"}) u_[n] = gl.GetUniformLocation(prog_, n);
    prog2_ = program(VS2, FS2);
    if (SDL_GL_ExtensionSupported("GL_EXT_texture_filter_anisotropic")) { gl.GetFloatv(GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT, &aniso_); aniso_ = std::min(aniso_, 8.f); }
    white_ = texture({1, 1, Bytes(4, 255)}, true);
    sheet_ = mesh({-1, 0, -1, 1, 0, -1, -1, 0, 1, 1, 0, 1}, {0, 1, 0, 0, 1, 0, 0, 1, 0, 0, 1, 0}, std::vector<float>(8), {0, 2, 1, 1, 2, 3});
    gl.GenVertexArrays(1, &vao2_); gl.GenBuffers(1, &vbo2_); gl.BindVertexArray(vao2_); gl.BindBuffer(GL_ARRAY_BUFFER, vbo2_);
    const int size[3] = {2, 2, 4}, off[3] = {0, 2, 4};
    for (GLuint i = 0; i < 3; i++) { gl.EnableVertexAttribArray(i); gl.VertexAttribPointer(i, size[i], GL_FLOAT, GL_FALSE, 32, reinterpret_cast<void*>(size_t(off[i]) * 4)); }
    gl.DepthFunc(GL_LEQUAL);
}
GLuint Renderer::texture(const Image& im, bool wrap, bool mipmaps) {
    GLuint t;
    gl.GenTextures(1, &t); gl.BindTexture(GL_TEXTURE_2D, t);
    gl.TexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, im.w, im.h, 0, GL_RGBA, GL_UNSIGNED_BYTE, im.rgba.data());
    if (mipmaps) gl.GenerateMipmap(GL_TEXTURE_2D);
    gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, mipmaps ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR);
    gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    if (mipmaps && aniso_ > 1) gl.TexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MAX_ANISOTROPY_EXT, aniso_);
    for (GLenum k : {GL_TEXTURE_WRAP_S, GL_TEXTURE_WRAP_T}) gl.TexParameteri(GL_TEXTURE_2D, k, wrap ? GL_REPEAT : GL_CLAMP_TO_EDGE);
    return t;
}
Prim Renderer::mesh(const std::vector<float>& pos, const std::vector<float>& nrm, const std::vector<float>& uv, const std::vector<uint32_t>& idx, const std::vector<std::vector<float>>& morph) {
    Prim p;
    gl.GenVertexArrays(1, &p.vao); gl.BindVertexArray(p.vao);
    auto buf = [&](int loc, const std::vector<float>& d, int n) {
        GLuint b;
        gl.GenBuffers(1, &b); gl.BindBuffer(GL_ARRAY_BUFFER, b); gl.BufferData(GL_ARRAY_BUFFER, GLsizeiptr(d.size() * 4), d.data(), GL_STATIC_DRAW);
        if (loc >= 0) { gl.EnableVertexAttribArray(GLuint(loc)); gl.VertexAttribPointer(GLuint(loc), n, GL_FLOAT, GL_FALSE, 0, nullptr); }
        return b;
    };
    buf(0, pos, 3); buf(1, nrm, 3);
    if (!uv.empty()) buf(2, uv, 2);
    for (auto& m : morph) p.morph.push_back(buf(-1, m, 3));
    GLuint e;
    gl.GenBuffers(1, &e); gl.BindBuffer(GL_ELEMENT_ARRAY_BUFFER, e); gl.BufferData(GL_ELEMENT_ARRAY_BUFFER, GLsizeiptr(idx.size() * 4), idx.data(), GL_STATIC_DRAW);
    gl.BindVertexArray(0);
    p.count = int(idx.size());
    return p;
}
Model* Renderer::model(const std::string& key) { auto i = models_.find(key); return i == models_.end() ? nullptr : i->second.get(); }
Model* Renderer::load(const Archives& a, const std::string& name) {
    std::string key = modelKey(name);
    if (Model* m = model(key)) return m;
    const Bytes* f = a.find("objects", key + ".npf");
    if (!f) return nullptr;
    auto m = std::make_unique<Model>();
    m->data = readModel(key, *f);
    for (MaterialData& t : m->data.mats) {
        m->mats.push_back({t.flags, t.blend, t.col, t.image.w ? texture(t.image, t.wrap) : white_});
        t.image.rgba = {};                              // now on the graphics card
    }
    for (NodeData& nd : m->data.nodes) {
        Node n{nd.t, nd.kind, {}};
        for (PrimData& q : nd.prims) { Prim p = mesh(q.pos, q.nrm, q.uv, q.idx, q.morph); p.mat = q.mat; n.prims.push_back(std::move(p)); }
        m->nodes.push_back(std::move(n));
    }
    return (models_[key] = std::move(m)).get();
}

// ---- drawing ----
void Renderer::begin(int w, int h, const Camera& cam, const Look& L, double seconds) {
    width = w; height = h; L_ = &L; calls = 0; late_.clear();
    gl.BindFramebuffer(GL_FRAMEBUFFER, fbo_);
    gl.Viewport(0, 0, w, h); gl.Enable(GL_DEPTH_TEST); gl.Disable(GL_BLEND); gl.DepthMask(GL_TRUE);
    gl.ClearColor(L.fog[0], L.fog[1], L.fog[2], 1); gl.Clear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    gl.UseProgram(prog_);
    camera(M4::persp(cam.fov, double(w) / h, .1, 400), M4::look(cam.eye, cam.at));
    V3 focus{float(cam.at[0]), float(cam.at[1]), float(cam.at[2])};
    auto v3 = [&](const char* n, const V3& v) { gl.Uniform3fv(U(n), 1, v.data()); };
    v3("sun", L.sun); v3("sunDir", L.dir); v3("fog", L.fog); v3("wa", L.waterAlpha); v3("ship", L.shipAt); v3("shipCol", L.shipCol); v3("focus", focus);
    gl.Uniform2f(U("fogR"), float(L.fogFrom), float(L.fogTo)); gl.Uniform1f(U("sec"), float(std::fmod(L.swaySpeed * seconds, 2 * PI))); gl.Uniform1f(U("deep"), float(L.deep));
    gl.Uniform4f(U("uvm"), 1, 1, 0, 0); gl.Uniform2f(U("W"), 0, 0);
    lights(false);
}
void Renderer::camera(const M4& P, const M4& V) { M4 m = P * V; gl.UniformMatrix4fv(U("VP"), 1, GL_FALSE, m.m); }
// Terrain and objects have different ambient light, and only the terrain is lit by the player's ship (EXE 0x41F870).
// Only the sea bed sways, never ships or buildings.
void Renderer::lights(bool terrain) {
    const V3 still{};
    gl.Uniform3fv(U("amb"), 1, (terrain ? L_->amb : L_->ambObj).data()); gl.Uniform1f(U("shipR"), terrain ? float(L_->shipRadius) : 0); gl.Uniform3fv(U("sway"), 1, (terrain ? L_->sway : still).data());
}
void Renderer::sky(bool on) {
    if (on) { gl.DepthMask(GL_FALSE); gl.Disable(GL_DEPTH_TEST); } else { gl.Enable(GL_DEPTH_TEST); gl.DepthMask(GL_TRUE); }
}
void Renderer::clearDepth() { gl.Clear(GL_DEPTH_BUFFER_BIT); }

void Renderer::draw(const Model& m, const M4& M, const Opt& opt, bool late) {
    for (size_t k = 0; k < m.nodes.size(); k++) {
        const Node& n = m.nodes[k];
        if (m.data.swap && k != size_t(opt.frame) % m.nodes.size()) continue;
        M4 N = M;
        if (n.t[0] != 0 || n.t[1] != 0 || n.t[2] != 0) N = N * M4::trs(n.t[0], n.t[1], n.t[2]);
        if (opt.node) if (auto e = opt.node(n)) N = N * *e;
        for (const Prim& p : n.prims) {
            Blend blend = opt.blend.value_or(m.mats[m.data.flip ? size_t(opt.frame) % m.mats.size() : size_t(p.mat)].blend);
            bool tr = blend == Blend::Additive || blend == Blend::Alpha;
            if (tr && !late) { Opt o = opt; o.node = nullptr; late_.push_back({&m, &p, N, std::move(o)}); }
            else drawPrim(m, p, N, opt, tr, blend);
        }
    }
}
void Renderer::drawPrim(const Model& m, const Prim& p, const M4& M, const Opt& o, bool tr, Blend blend) {
    const Material& t = m.mats[m.data.flip ? size_t(o.frame) % m.mats.size() : size_t(p.mat)];
    gl.Uniform1i(U("mode"), o.mode != Mode::Auto ? int(o.mode) : blend == Blend::Additive ? 2 : 0);
    gl.Uniform1f(U("cut"), blend == Blend::Key ? .5f : 0);
    if (o.uv) gl.Uniform4f(U("uvm"), (*o.uv)[0], (*o.uv)[1], (*o.uv)[2], (*o.uv)[3]);
    gl.Uniform4f(U("col"), t.col[0] * o.tint[0], t.col[1] * o.tint[1], t.col[2] * o.tint[2], t.col[3] * o.tint[3]);
    if (tr) { gl.Enable(GL_BLEND); gl.DepthMask(GL_FALSE); if (blend == Blend::Additive) gl.BlendFunc(GL_ONE, GL_ONE); else gl.BlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA); }
    gl.BindTexture(GL_TEXTURE_2D, o.tex ? o.tex : t.tex); gl.UniformMatrix4fv(U("M"), 1, GL_FALSE, M.m); gl.BindVertexArray(p.vao);
    if (!p.morph.empty()) {
        size_t F = p.morph.size() + 1;
        double f = std::fmod(o.anim, double(F));
        size_t a = size_t(f), b = (a + 1) % F, q[2] = {a, b};
        for (GLuint i = 0; i < 2; i++) {
            if (!q[i]) { gl.DisableVertexAttribArray(3 + i); continue; }
            gl.BindBuffer(GL_ARRAY_BUFFER, p.morph[q[i] - 1]); gl.EnableVertexAttribArray(3 + i); gl.VertexAttribPointer(3 + i, 3, GL_FLOAT, GL_FALSE, 0, nullptr);
        }
        gl.Uniform2f(U("W"), a ? float(1 - (f - double(a))) : 0, b ? float(f - double(a)) : 0);
    }
    gl.DrawElements(GL_TRIANGLES, p.count, GL_UNSIGNED_INT, nullptr);
    calls++;
    if (!p.morph.empty()) gl.Uniform2f(U("W"), 0, 0);
    if (o.uv) gl.Uniform4f(U("uvm"), 1, 1, 0, 0);
    if (tr) { gl.Disable(GL_BLEND); gl.DepthMask(GL_TRUE); }
}
void Renderer::water(double x, double z) {
    const V3 still{};
    gl.Enable(GL_BLEND); gl.BlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA); gl.DepthMask(GL_FALSE);
    gl.Uniform1i(U("mode"), 3); gl.Uniform4f(U("col"), L_->waterCol[0], L_->waterCol[1], L_->waterCol[2], 1);
    gl.Uniform3fv(U("amb"), 1, L_->amb.data()); gl.Uniform1f(U("shipR"), 0); gl.Uniform3fv(U("sway"), 1, still.data());
    M4 M = M4::scaled(x, .01, z, 0, 0, 60);
    gl.UniformMatrix4fv(U("M"), 1, GL_FALSE, M.m); gl.BindVertexArray(sheet_.vao); gl.DrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_INT, nullptr);
    calls++;
    gl.Disable(GL_BLEND); gl.DepthMask(GL_TRUE); lights(false);
}
void Renderer::end() {
    for (const Late& l : late_) drawPrim(*l.m, *l.p, l.M, l.o, true, l.o.blend.value_or(l.m->mats[l.m->data.flip ? size_t(l.o.frame) % l.m->mats.size() : size_t(l.p->mat)].blend));
    late_.clear();
}

// ---- flat pictures: colours are premultiplied with their opacity ----
void Renderer::begin2D(double unitsHigh) {
    h2_ = unitsHigh; w2_ = unitsHigh * width / height;
    gl.UseProgram(prog2_); gl.Disable(GL_DEPTH_TEST); gl.Enable(GL_BLEND); gl.BlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA); gl.BindVertexArray(vao2_);
    v2_.clear();
}
void Renderer::flush2D() {
    if (v2_.empty()) return;
    gl.BindTexture(GL_TEXTURE_2D, tex2_); gl.BindBuffer(GL_ARRAY_BUFFER, vbo2_);
    gl.BufferData(GL_ARRAY_BUFFER, GLsizeiptr(v2_.size() * 4), v2_.data(), GL_STREAM_DRAW); gl.DrawArrays(GL_TRIANGLES, 0, GLsizei(v2_.size() / 8));
    calls++; v2_.clear();
}
static void corner(std::vector<float>& v, double x, double y, double u, double w, const std::array<float, 4>& c) {
    v.insert(v.end(), {float(x), float(y), float(u), float(w), c[0] * c[3], c[1] * c[3], c[2] * c[3], c[3]});
}
static void quad(std::vector<float>& v, double x0, double y0, double x1, double y1, double u0, double v0, double u1, double v1, const std::array<float, 4>& a, const std::array<float, 4>& b) {
    corner(v, x0, y0, u0, v0, a); corner(v, x1, y0, u1, v0, a); corner(v, x1, y1, u1, v1, b);
    corner(v, x0, y0, u0, v0, a); corner(v, x1, y1, u1, v1, b); corner(v, x0, y1, u0, v1, b);
}
void Renderer::rect(double x, double y, double w, double h, std::array<float, 4> top, std::array<float, 4> bottom) {
    if (tex2_ != white_) { flush2D(); tex2_ = white_; }
    quad(v2_, x / w2_ * 2 - 1, 1 - y / h2_ * 2, (x + w) / w2_ * 2 - 1, 1 - (y + h) / h2_ * 2, 0, 0, 1, 1, top, bottom);
}
void Renderer::picture(GLuint tex, double x, double y, double w, double h, double u0, double v0, double u1, double v1, std::array<float, 4> c) {
    if (tex2_ != tex) { flush2D(); tex2_ = tex; }
    quad(v2_, x / w2_ * 2 - 1, 1 - y / h2_ * 2, (x + w) / w2_ * 2 - 1, 1 - (y + h) / h2_ * 2, u0, v0, u1, v1, c, c);
}
void Renderer::end2D() { flush2D(); gl.Disable(GL_BLEND); gl.Enable(GL_DEPTH_TEST); }

// ---- pictures for tests ----
static GLuint target(int w, int h, int samples, bool depth) {
    GLuint f, r[2];
    gl.GenFramebuffers(1, &f); gl.BindFramebuffer(GL_FRAMEBUFFER, f); gl.GenRenderbuffers(2, r);
    gl.BindRenderbuffer(GL_RENDERBUFFER, r[0]); gl.RenderbufferStorageMultisample(GL_RENDERBUFFER, samples, GL_RGBA8, w, h); gl.FramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, r[0]);
    if (depth) { gl.BindRenderbuffer(GL_RENDERBUFFER, r[1]); gl.RenderbufferStorageMultisample(GL_RENDERBUFFER, samples, GL_DEPTH_COMPONENT24, w, h); gl.FramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, r[1]); }
    need(gl.CheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE, "cannot draw into a picture");
    return f;
}
void Renderer::offscreen(int w, int h) { out_ = target(w, h, 0, false); fbo_ = target(w, h, 4, true); }
bool Renderer::save(const std::string& path) {
    if (out_) { gl.BindFramebuffer(GL_READ_FRAMEBUFFER, fbo_); gl.BindFramebuffer(GL_DRAW_FRAMEBUFFER, out_); gl.BlitFramebuffer(0, 0, width, height, 0, 0, width, height, GL_COLOR_BUFFER_BIT, GL_NEAREST); }
    gl.BindFramebuffer(GL_READ_FRAMEBUFFER, out_);
    Bytes px(size_t(width) * height * 3), up(px.size());
    gl.PixelStorei(GL_PACK_ALIGNMENT, 1); gl.ReadPixels(0, 0, width, height, GL_RGB, GL_UNSIGNED_BYTE, px.data());
    size_t row = size_t(width) * 3;
    for (int y = 0; y < height; y++) std::memcpy(&up[size_t(y) * row], &px[size_t(height - 1 - y) * row], row);
    SDL_Surface* s = SDL_CreateSurfaceFrom(width, height, SDL_PIXELFORMAT_RGB24, up.data(), int(row));
    bool ok = s && SDL_SavePNG(s, path.c_str());
    SDL_DestroySurface(s);
    return ok;
}
unsigned Renderer::error() { return gl.GetError(); }
