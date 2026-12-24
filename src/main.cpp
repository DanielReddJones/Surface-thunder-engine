// Start-up: finds the game's files, opens the window and runs the main loop.
#include "game.h"
#include <SDL3/SDL_main.h>
#include <cstdio>

static const char* HELP =
    "Surface Thunder engine\n\n"
    "Put this program in the folder where Battleship: Surface Thunder is installed and start it.\n\n"
    "  --game FOLDER       use the game files in this folder\n"
    "  --mission NAME      start another mission, such as msn01-00\n"
    "  --window            start in a window instead of full screen\n"
    "  --check             read every game file and report what fails\n"
    "  --extract FOLDER    unpack the game's archives there\n"
    "  --test KEY=VALUE..  run without a player and print the result (see src/test.cpp)\n";

static bool extract(const Archives& a, const std::string& to) {
    int n = 0;
    for (auto& [name, files] : a.all()) {
        std::string dir = to + "/" + name;
        if (!SDL_CreateDirectory(dir.c_str())) return false;
        for (auto& [f, b] : files) {
            std::string safe = f;
            for (char& c : safe) if (c == '/' || c == '\\' || c == ':') c = '_';
            if (safe.empty() || safe[0] == '.') continue;
            if (!SDL_SaveFile((dir + "/" + safe).c_str(), b.data(), b.size())) return false;
            n++;
        }
    }
    SDL_Log("%d files unpacked", n);
    return true;
}

static int run(int argc, char** argv) {
    Settings set;
    std::string folder, unpack;
    bool window = false, check = false, test = false;
    std::map<std::string, std::string> q;
    for (int i = 1; i < argc; i++) {
        std::string s = argv[i];
        auto value = [&] { if (i + 1 >= argc) throw std::runtime_error(s + " needs a value"); return std::string(argv[++i]); };
        if (test && s.rfind("--", 0) != 0) { size_t e = s.find('='); q[s.substr(0, e)] = e == std::string::npos ? "" : s.substr(e + 1); }
        else if (s == "--game") folder = value();
        else if (s == "--mission") set.mission = value();
        else if (s == "--window") window = true;
        else if (s == "--check") check = true;
        else if (s == "--extract") unpack = value();
        else if (s == "--test") test = true;
        else { SDL_Log("%s", HELP); return s == "--help" || s == "-h" ? 0 : 2; }
    }
    Archives a;
    if (!folder.empty() ? !a.open(folder) : !(a.open(SDL_GetBasePath() ? SDL_GetBasePath() : ".") || a.open(".")))
        throw std::runtime_error("The game's files were not found.\n\nPut this program in the folder where Battleship: Surface Thunder is installed. That folder contains Objects.mgf and Maps.mgf.");
    if (check) return checkAll(a) ? 1 : 0;
    if (!unpack.empty()) { if (!extract(a, unpack)) throw std::runtime_error(SDL_GetError()); return 0; }

    int w = 1280, h = 720;
    if (test) {
        set.silent = true;
        if (q.count("seed")) set.seed = SDL_atoi(q["seed"].c_str());
        if (q.count("zoom")) set.zoom = SDL_atof(q["zoom"].c_str());
        if (q.count("size")) SDL_sscanf(q["size"].c_str(), "%dx%d", &w, &h);
        need(w > 0 && h > 0 && w <= 8192 && h <= 8192, "size");
    }
    if (!SDL_Init(test ? SDL_INIT_VIDEO : SDL_INIT_VIDEO | SDL_INIT_AUDIO) && !SDL_Init(SDL_INIT_VIDEO)) throw std::runtime_error(SDL_GetError());
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3); SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE); SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
    SDL_GL_SetAttribute(SDL_GL_ALPHA_SIZE, 0);           // SDL asks for a see-through window by default, which Wine may not have
    SDL_Window* win = nullptr;
    SDL_GLContext ctx = nullptr;
    for (int samples : {4, 0}) {                         // smooth edges if the driver can
        SDL_GL_SetAttribute(SDL_GL_MULTISAMPLEBUFFERS, samples ? 1 : 0); SDL_GL_SetAttribute(SDL_GL_MULTISAMPLESAMPLES, samples);
        SDL_WindowFlags f = SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY | (test ? SDL_WINDOW_HIDDEN : window ? 0 : SDL_WINDOW_FULLSCREEN);
        win = SDL_CreateWindow("Surface Thunder engine", 1280, 720, f);
        if (win && (ctx = SDL_GL_CreateContext(win))) break;
        if (win) SDL_DestroyWindow(win);
        win = nullptr;
    }
    if (!ctx) throw std::runtime_error(std::string("This needs a graphics driver with OpenGL 3.3.\n\n") + SDL_GetError());

    int result = 0;
    {
        Renderer R;
        if (test) {
            R.offscreen(w, h);
            Game g(a, R, set);
            result = runTest(g, R, q, w, h);
        } else {
            SDL_GL_SetSwapInterval(1);
            Game g(a, R, set);
            double last = double(SDL_GetTicksNS()) / 1e6, left = 0;
            bool cursor = true;
            while (!g.quit) {
                SDL_Event e;
                while (SDL_PollEvent(&e)) switch (e.type) {
                case SDL_EVENT_QUIT: g.quit = true; break;
                case SDL_EVENT_WINDOW_FOCUS_LOST: g.releaseKeys(); break;
                case SDL_EVENT_KEY_DOWN:
                    if (!e.key.repeat && (e.key.scancode == SDL_SCANCODE_F || (e.key.scancode == SDL_SCANCODE_RETURN && e.key.mod & SDL_KMOD_ALT))) { SDL_SetWindowFullscreen(win, !(SDL_GetWindowFlags(win) & SDL_WINDOW_FULLSCREEN)); break; }
                    if (e.key.mod & (SDL_KMOD_CTRL | SDL_KMOD_ALT | SDL_KMOD_GUI)) break;
                    [[fallthrough]];
                case SDL_EVENT_KEY_UP: g.key(e.key.scancode, e.key.down, e.key.repeat, e.key.mod & SDL_KMOD_SHIFT); break;
                case SDL_EVENT_MOUSE_MOTION: case SDL_EVENT_MOUSE_BUTTON_DOWN: {
                    int ww = 1, wh = 1;
                    SDL_GetWindowSize(win, &ww, &wh);
                    bool click = e.type == SDL_EVENT_MOUSE_BUTTON_DOWN;
                    g.mouse((click ? e.button.x : e.motion.x) / std::max(1, ww), (click ? e.button.y : e.motion.y) / std::max(1, wh), click && e.button.button == SDL_BUTTON_LEFT);
                    break;
                }
                default: break;
                }
                double now = double(SDL_GetTicksNS()) / 1e6;
                left += std::min(100., now - last); last = now;
                while (left >= 16) { left -= 16; if (!g.paused()) g.tick(16); }
                if (g.paused() != cursor) { cursor = g.paused(); if (cursor) SDL_ShowCursor(); else SDL_HideCursor(); }
                SDL_GetWindowSizeInPixels(win, &w, &h);
                if (w > 0 && h > 0 && !(SDL_GetWindowFlags(win) & SDL_WINDOW_MINIMIZED)) { g.frame(now, w, h); SDL_GL_SwapWindow(win); } else SDL_Delay(50);
            }
        }
    }
    SDL_GL_DestroyContext(ctx);
    SDL_DestroyWindow(win);
    return result;
}

// On Windows SDL's messages only reach a debugger, so they are written out here
static void SDLCALL print(void*, int, SDL_LogPriority, const char* text) { std::fprintf(stderr, "%s\n", text); std::fflush(stderr); }

int main(int argc, char** argv) {
    SDL_SetLogOutputFunction(print, nullptr);
    int r = 1;
    bool quiet = false;
    for (int i = 1; i < argc; i++) if (!SDL_strcmp(argv[i], "--test") || !SDL_strcmp(argv[i], "--check")) quiet = true;
    try { r = run(argc, argv); }
    catch (const std::exception& e) {
        SDL_Log("%s", e.what());
        if (!quiet) SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Surface Thunder engine", e.what(), nullptr);
    }
    SDL_Quit();
    return r;
}
