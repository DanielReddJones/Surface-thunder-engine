# Surface-thunder-engine
An open source engine for Battleship: Surface Thunder

Goal: play the original game at full resolution on modern systems without its
old DirectX code. So far: format research, plus a playable first mission.

## Play

    python3 play.py            # add --game "DIR" if the game is not found

This needs Python 3, a browser with WebGL2 and your own copy of the game. The
first run decodes the game's data into `local/`. Controls are the original's:
arrows steer and set throttle, W A S D fire, M map, + and - zoom, F full screen, Esc pause.

- `play.py` - prepares the data and serves the page to this computer only
- `engine/sim.js` - rules, movement, and an interpreter for the original scripts
- `engine/render.js`, `engine/main.js` - drawing, controls, sound

Comments mark what was read from the original program ("EXE") and what is
invented ("GUESS"). Known guesses: how fast a held throttle key steps (every
0.1 s), how quickly the camera follows, gate wall spacing, explosion and smoke
effects, enemy route finding, how sunk ships go down, and score for sinking things.

The look comes from each mission's own tuning file (light, fog, water, camera), so
nothing is set per mission in the code. `docs/FORMATS.md` has the rules. On purpose
different from 2000: any resolution, smoothed edges and textures, and light
directions averaged where terrain tiles meet, which removes visible seams.
Missions 20 to 29 have no tuning file or chart; they use mission 1's settings.

Guns follow the original: the player's shells go straight at fixed angles (0,
70, 180 and -70 degrees from the bow) with no aiming help, enemy turrets turn 90
degrees a second and fire once they point at you, and the three-barrelled
ranging turret fires a fan of three.

Missing: music, power-ups, submarines, aircraft, menus and saving. Other missions
open with `?mission=msn01-00` but mostly lack script commands they need.

Test: `python3 tools/test_engine.py OUT_DIR 'win=bot=1&until=600&seed=3'` lets an
autopilot play the mission in headless Firefox and saves a picture. `check=1`
tests guns, turrets, throttle and the gate switch one by one. `whirl=700` shows
the ship 700 ms after it enters the whirlpool. `at=x,z,heading&then=ms` puts the ship
somewhere first; `sail=1` holds full speed and `boom=1` adds an explosion.

## Contents

- `docs/INVENTORY.md` - every installed file, plus the CD
- `docs/FORMATS.md` - format specification, with what is still unknown
- `tools/` - Python 3 research scripts (no dependencies)
- `screenshots/` - pictures of the original, for comparison. Not in the repository
- `local/` - data extracted from the game. Copyrighted: git-ignored, do not
  publish. Players must supply their own copy of the game.

## Scripts

    GAME=".../Hasbro Interactive/Battleship SURFACE THUNDER"
    CD="/path/to/the/CD/resource"
    X=local/extracted

    python3 -I tools/extract_mgf.py "$GAME" $X          # unpack all archives
    python3 -I tools/decode_images.py $X local/images Battleship0.npf   # PNGs
    python3 -I tools/decode_sprites_fonts.py $X local/images     # PNGs + metrics
    python3 -I tools/preview_sprites_fonts.py $X local/images    # contact sheets
    python3 -I tools/decode_models.py $X local/models             # .glb files
    python3 -I tools/preview_models.py local/models -            # validate them
    python3 -I tools/preview_models.py local/models out.png Battleship0 shark@8
    python3 -I tools/decode_missions.py $X "$GAME/Battleship2.exe" local/missions
    python3 -I tools/check_formats.py $X
    python3 -I tools/check_text.py $X
    python3 -I tools/check_models_terrain.py $X
    python3 -I tools/check_missions.py $X
    python3 -I tools/check_scripts_career.py $X "$GAME/OFFICER.buc"
    python3 -I tools/inspect_exe.py "$GAME/Battleship2.exe" $X
    python3 -I tools/check_music.py "$CD"/music.mgf
    python3 -I tools/list_or_extract_mgf.py "$CD"/movies.mgf [OUTPUT_DIR]

`render_raw.py` draws a raw byte range as an image, for guessing layouts.
These are exploratory scripts, not polished tools.

## Legal

This project contains no files, pictures, sounds, text or program code from the
game. You need your own copy. It is not affiliated with or endorsed by Hasbro;
the game and its names belong to their owners. The MIT licence covers this
project's own code only. Never commit game files or
anything decoded from them: `.gitignore` blocks everything not explicitly allowed.
