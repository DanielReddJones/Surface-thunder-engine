# Inventory

## Install folder (19 files)
| File | Bytes | Identification | Status |
|---|---|---|---|
| Battleship2.exe | 622592 | PE32, VC++ 6, built 2000-08-31, no symbols | Needs RE |
| binkw32.dll | 286208 | RAD Bink player | Standard |
| ai.mgf | 113097 | Archive: 379 .gle, 2 .slg | Container solved |
| Data.mgf | 580038 | Archive: 27 .fem, 25 .ini, 4 .sai, 3 .txt, 1 .mak | Container solved |
| English.mgf | 24177 | Archive: 32 .mgText | Container solved |
| Fonts.MGF | 4421487 | Archive: 31 .mgFont, 1 .mak | Container solved |
| Maps.mgf | 4005258 | Archive: 32 .geo, 34 .gmb, 2 .mgTile, 2 .m2d | Container solved |
| Objects.mgf | 42419356 | Archive: 422 .npf | Container solved |
| Pics.mgf | 1007328 | Archive: 7 .mgp, 1 .mak | Container solved |
| Sounds.mgf | 12247936 | Archive: 84 .mgSnd | Container solved |
| Sprites.mgf | 720602 | Archive: 74 .mgs, 1 .mak | Container solved |
| classic.kef / ultimate.kef | 237 / 1391 | Key bindings (10 / 60) | Solved |
| battleship.cfg | 136 | Binary settings, written by the game | Fields unknown |
| (officer name).buc | 216 | Officer/career save | Records solved, fields unknown |
| DisplaySettings.ini | 151 | Text settings | Standard |
| ReadMe.txt / readme.htm | 8931 / 10905 | Documentation | Standard |
| Uninst.isu | 14394 | InstallShield uninstall log | Ignore |

## CD (needed; loaded from `Resource\` and not installed)
- `resource/music.mgf`: 12 `.mgMusic` tracks, 22050 Hz stereo 16-bit PCM
- `resource/movies.mgf`: 6 Bink videos (IntroHD/LD, MGILogoHD/LD, Waves, Waves_text)
- The rest is the installer, DirectX setup and registration; not needed.

## EXE dependencies
Interfaces found by GUID: IDirectDraw4, IDirect3D3, IDirectInputDevice2,
IDirectPlay4A (TCP/IP and IPX). Imports: DDRAW, DSOUND, binkw32, GDI32, USER32.
No DirectX 7 interface GUIDs were found, despite the readme asking for 7.0a.

## Referenced but absent from the game's own data
- Timer90secs.slg (Msn04-00.gmb), GiantZepplinShadow.npf (BShipShip.gmb)
- SkyCylinder01.npf, SkyDome00.npf (tweak .ini files and EXE)
- Sounds ExplosionMedium4, ExplosionSmall4, SplashLarge2
