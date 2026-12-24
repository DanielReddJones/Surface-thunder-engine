# Surface-thunder-engine
An open source engine for Battleship: Surface Thunder

Goal: play the original game at full resolution on modern systems without its
old DirectX code. So far: a playable first mission. Written in C++ with SDL 3 and
OpenGL 3.3. You need your own copy of the game.

## Install

Windows, 64-bit:

1. Open the folder where the game is installed, usually
   `C:\Program Files (x86)\Hasbro Interactive\Battleship SURFACE THUNDER`.
2. Rename the original `Battleship2.exe` to `Battleship2-original.exe`.
3. Copy this project's `Battleship2.exe` there. The game's shortcuts now start it.

To go back, delete the new file and rename the original again. Nothing else in the
folder is changed: the engine only reads the game's `.mgf` files.

Linux: put `surface-thunder` in the game's folder, or start it with
`--game "FOLDER"`. It needs SDL 3.4.

## Play

Controls are the original's: arrows steer and set throttle, W A S D fire, M map,
\+ and - zoom, F or Alt+Enter full screen, Esc pause and quit. `--window` starts in a window,
`--mission msn01-00` opens another mission, though most still lack script commands
they need. `--help` lists the rest.

Missing: music, power-ups, submarines, aircraft, the original's menus, and saving.

## Build

Needs CMake 3.20 and a C++17 compiler. SDL is downloaded if it is not installed.

    cmake -S . -B build
    cmake --build build --config Release

On Windows SDL is built into the program, so `Battleship2.exe` is the only file
to copy. To build it from Linux without a Windows compiler, see `cmake/zig-windows.cmake`.

## Code

- `src/formats` - reads the game's files: archives, models, missions, scripts, sprites, fonts, sounds
- `src/sim` - rules, movement, and an interpreter for the original scripts
- `src/render` - OpenGL drawing
- `src/terrain`, `src/game` - landscape, view, instruments, menus, controls, sound
- `src/test` - automatic tests
- `docs/FORMATS.md` - format specification, with what is still unknown
- `docs/INVENTORY.md` - every installed file, plus the CD

Comments mark what was read from the original program ("EXE") and what is
invented ("GUESS"). Known guesses: how fast a held throttle key steps (every
0.1 s), how quickly the camera follows, gate wall spacing, explosion and smoke
effects, enemy route finding, how sunk ships go down, and score for sinking things.

The look comes from each mission's own tuning file (light, fog, water, camera), so
nothing is set per mission in the code. On purpose different from 2000: any
resolution, smoothed edges and textures, and light directions averaged where
terrain tiles meet, which removes visible seams. Missions 20 to 29 have no tuning
file or chart; they use mission 1's settings.

Guns follow the original: the player's shells go straight at fixed angles (0,
70, 180 and -70 degrees from the bow) with no aiming help, enemy turrets turn 90
degrees a second and fire once they point at you, and the three-barrelled
ranging turret fires a fan of three.

## Test

    surface-thunder --game "FOLDER" --check                  # read every game file
    surface-thunder --game "FOLDER" --test bot until=900     # an autopilot plays the mission
    surface-thunder --game "FOLDER" --test check             # guns, turrets, throttle, gate switch
    surface-thunder --game "FOLDER" --test at=-3.6,-60,90 then=3000 sail=on out=picture.png

`src/test.cpp` lists all options. `SDL_VIDEODRIVER=offscreen` runs them without a
screen on Linux. `--extract FOLDER` unpacks the game's archives for research; keep
the result to yourself, it is copyrighted. The first version of this project was
written in Python and JavaScript, with more research scripts: see commit 5b22514.

## Legal

This project contains no pictures, sounds, story text or program code from the
game. You need your own copy. It is not affiliated with or endorsed by Hasbro;
the game and its names belong to their owners. The MIT licence covers this
project's own code only. Never commit game files or anything decoded from them:
`.gitignore` blocks everything not explicitly allowed.
