# bloodborne-ounce

<p align="center">
<img src="docs/screenshots/gameplay.jpg" width="49%"> <img src="docs/screenshots/cheats.jpg" width="49%">
<img src="docs/screenshots/trophies.jpg" width="49%"> <img src="docs/screenshots/launcher.jpg" width="49%">
</p>

Bloodborne for the Nintendo Switch 2, as homebrew. it runs your own copy of the PS4 game
(version 1.09, any region), The Old Hunters included, with a launcher for settings, mods, cheats,
patches and online play through The Hunter's Dream.

no game files come with this project. the app has to be built from your own copy of the game, on
your own computer, with the builder described below. the result is yours alone: don't share it.

this project is not affiliated with Sony Interactive Entertainment, FromSoftware or Nintendo.

## contents
- [what you need](#what-you-need)
- [building the app](#building-the-app)
- [installing](#installing)
- [controls](#controls)
- [settings](#settings)
- [saves](#saves)
- [mods, cheats and patches](#mods-cheats-and-patches)
- [online play](#online-play)
- [trophies](#trophies)
- [performance](#performance)
- [when something goes wrong](#when-something-goes-wrong)
- [how it works](#how-it-works)
- [building from source](#building-from-source)
- [where things are in the source](#where-things-are-in-the-source)
- [credits](#credits)
- [licence](#licence)

## what you need
- a Switch 2 with kaiHEN 20261201.1 or newer.
- a decrypted Bloodborne 1.09 game dump, from any region: the game folder with `eboot.bin`, `sce_sys/`
  and the game's data, with the 1.09 update applied.
- a Mac or a Linux PC to build the app once (on Windows, WSL). about 3 GB of free space.
- an SD card with room for your game folder (about 32 GB) and the app (about 120 MB).
- for online play, an account at [The Hunter's Dream](https://thehuntersdream.com) (free).

## building the app
the release comes with the builder, `bloodborne-ounce-builder-<version>.tar.gz`. it turns your
game's code into a Switch 2 app on your computer.

1. install devkitPro ([getting started](https://devkitpro.org/wiki/Getting_Started)), then its
   devkitA64 and switch-tools:
   ```
   sudo dkp-pacman -S devkitA64 switch-tools
   ```
2. install a C compiler and Python 3.9 or newer. on a Mac: `xcode-select --install`. on Debian or
   Ubuntu: `sudo apt install clang python3`.
3. unpack the builder and run it on your game folder:
   ```
   tar -xzf bloodborne-ounce-builder-<version>.tar.gz
   bash bloodborne-ounce-builder-<version>/build-nro.sh /path/to/game
   ```
   it takes 15–30 minutes and writes `bloodborne-ounce.nro` next to `build-nro.sh`.

what it does, step by step:
1. builds the recompiler (bbrecomp, with bbcpu and the Zydis x86 decoder) for your computer.
2. reads `eboot.bin` and checks that it is the 1.09 executable.
3. writes each of the game's functions out as C, then rewrites that C for speed. the C is checked
   file by file against the C the tested build was made from.
4. compiles the C for the Switch 2 with devkitA64 (about 10 minutes on 8 cores).
5. links it with the rest of the app, which comes prebuilt in the builder (`link/`).
6. makes the NRO: name and version, the RomFS (the built-in patch file and trophy icons) and a
   menu icon made from your `sce_sys/icon0.png`.

at the end it says whether the app's code matches the tested build byte for byte. with devkitA64's
GCC 15.2.0 it does; with another GCC it won't, and the app should still work, but it can't
[update itself](#updating).

the builder keeps its work in `work/`: running it again is quicker. `work/` holds code made from
your game, so keep it to yourself, and delete it when you're done.

if something fails:
- "not Bloodborne 1.09": the `eboot.bin` is from another version. if your game and the 1.09 update
  are in separate folders, use the update's `eboot.bin`.
- every step writes a log to `work/logs/`; the error names the one to read.
- `JOBS=4 bash build-nro.sh …` compiles fewer files at once if the computer runs out of memory.

## installing
everything lives in one folder on the SD card, `sdmc:/switch/bloodborne-ounce/`:

| path | what it is |
|---|---|
| `bloodborne-ounce.nro` | the app |
| `<title ID>/` | your game folder, named by its title ID (for example `CUSA00900`) |
| `config.ini` | your settings (written at the first start; the launcher edits it) |
| `user/` | saves, trophies, `user/cheats` (.json) and `user/patches` (.xml) |
| `mods/<mod>/dvdroot_ps4/` | mods: files here are read in place of the game's own |
| `logs/` | logs of the last 10 runs |

copy files in binary mode. some FTP apps copy files without an extension as text, which changes
bytes in them (saves especially).

start the app from the homebrew menu. the first start shows the launcher; **start** runs the game.
the first visit to each area builds its shaders while you play (see [performance](#performance)).

## updating
from 0.2.0 on, the launcher looks for a new version on GitHub when it opens. when there is one,
**updates** on its first screen becomes **update available**; open it to install the new version. it
downloads a patch of a few MB, makes the new app from the one you have, checks it and restarts. your
saves, settings, mods, saved shaders and icon stay as they are.

a patch holds only the port's own code, so some versions still need the new builder, and the launcher
says so:
- when the new version changes how the game's code itself is made.
- when your app's code doesn't match the tested build (the builder tells you at the end).

then build it as above and replace `bloodborne-ounce.nro` on the SD card.

## controls
- the game's controls are the PS4's, on the Switch 2's buttons. − is the touchpad.
- **tap + and −** together: the in-game menu (settings, trophies, overlay).
- **hold + and −**: back to the launcher.
- **hold L or R** while the game starts: opens the launcher when "launcher at start" is off.

## settings
every setting is in the launcher and in `config.ini`. changes in the launcher apply at the next
start unless the in-game menu says otherwise. − on a setting puts it back to its default.

### display
| setting | what it is | default |
|---|---|---|
| frame rate | the most frames a second: 30, 40, 60 or uncapped. from 30 to 60 the game runs at its real speed; below 30 it slows down, as on the PS4. | 60 |
| 30 FPS cutscenes | plays cutscenes at 30 FPS. turn it off for a mod that makes cutscenes run at 60. | on |
| render resolution | the size the 3D scene is drawn at: 800x450 to native (1920x1080). lower is faster. the HUD and menus stay at 1920x1080. | 1280x720 |
| model detail | how much detail models keep at a distance: lowest to highest. | game's own |
| texture filtering | how sharp textures look at an angle: game's own, 2x to 16x. | game's own |

### effects
| setting | what it is | default |
|---|---|---|
| motion blur | the game's motion blur. | off |
| ambient occlusion | soft shadows where surfaces meet (SSAO). | off |
| dynamic shadows | shadows cast by moving lights. | off |
| depth of field | blur on what is out of focus. | on |
| bloom | the glow around bright lights. | on |
| chromatic aberration | colour fringes near the edges of the screen. | on |
| anti-aliasing | the game's own anti-aliasing. | on |
| screen-space reflections | reflections the original game never used. | off |

### performance
| setting | what it is | default |
|---|---|---|
| 1080p light grid | sizes the game's light grid for 1080p, for fewer light draws. | off |
| lighter corpse physics | corpses and loose objects are harder to push around, for less physics work. | off |
| shader pre-cache | builds saved shaders at start, so they don't hitch in play. | on |
| wait for shaders | waits for a shader still being built, instead of skipping that draw for a moment. | on |

### overlay
| setting | what it is | default |
|---|---|---|
| shader overlay | shows "caching shaders" at the top right while shaders are being built. | on |
| performance overlay | a panel at the top right: frame rate, frame time, frame-time graph, clocks, temperature, memory, battery (each can be switched on or off). | off |

### game
| setting | what it is | default |
|---|---|---|
| skip intro videos | skips the logo videos at start. | off |
| button prompts | the button icons in the game: Switch 2 or PlayStation. | Switch 2 |
| swap A/B and X/Y | swaps A with B and X with Y. | off |
| trophy popups | shows a popup when a trophy unlocks. | on |
| trophy key | your PS4's trophy key (see [trophies](#trophies)). set it in `config.ini`. | — |
| the old hunters | makes the DLC's areas available (`old_hunters` in `config.ini`). | on |

### launcher
| setting | what it is | default |
|---|---|---|
| launcher at start | shows the launcher before the game starts. | on |
| check at start | looks for a new version on GitHub when the launcher opens (`update_check` in `config.ini`). | on |
| use cheats | uses the cheats switched on in the launcher (files in `user/cheats`). | on |
| use patches | starts the game with the patches switched on in the launcher (files in `user/patches`). | on |
| use mods | uses the mods switched on in the launcher's mods page (folders in `mods`). | on |

### online
| setting | what it is | default |
|---|---|---|
| online play | co-op, messages and bloodstains through The Hunter's Dream. turns off cheats, patches and mods. | off |

## saves
- saves live in `user/savedata/1/<title ID>/`, under your game's title ID.
- to bring in a PS4 save, put its folder (for example `SPRJ0005`, holding `userdata0000` to
  `userdata0010`) there. PS4 saves must be decrypted first.
- copy saves in binary mode. if a copy changed some bytes anyway, the app repairs it the first time
  the game opens it, and keeps the copy as it was in `user/savedata/deleted/`.

## mods, cheats and patches
- **mods:** each mod is a folder, `mods/<mod>/dvdroot_ps4/`, holding files laid out as in the game's
  own `dvdroot_ps4`. files there are read in place of the game's. the launcher's mods page has a
  switch for each mod. check each mod's licence before you share it.
- **cheats:** `.json` files in `user/cheats`, in shadPS4's cheat format. `user/cheats/bloodborne-ounce.json`
  comes with the port. switch them on in the launcher or the in-game menu.
- **patches:** `.xml` files in `user/patches`, in shadPS4's patch format. `user/patches/bloodborne-ounce.xml`
  comes with the port. patches apply when the game starts.
- online play turns cheats, patches and mods off, so modified games stay out of other players' worlds.

## online play
online play goes through [The Hunter's Dream](https://thehuntersdream.com), a community server for
Bloodborne. it covers co-op, chalice dungeons, messages and bloodstains, with other bloodborne-ounce
players and the server's other players.

1. in the launcher, open **online** and choose **link account**.
2. it shows a code and an address: open the address on your phone or computer, sign in to The
   Hunter's Dream and enter the code.
3. turn **online play** on and start the game.

the link is stored in `config.ini` (`online_name`, `online_token`): keep that file to yourself.
**unlink account** removes it. the game's own requests to Sony's servers go to The Hunter's Dream
instead; nothing is sent to Sony.

## trophies
trophies the game unlocks are kept in `user/trophies/` and shown in a popup, and the in-game menu
has a trophies page. their names, grades and the platinum need the PS4 trophy key: 32 hex digits
from your own PS4's system software, the same key shadPS4 asks for. it doesn't come with the port.
set it in `config.ini`:
```
trophy_key = <32 hex digits>
```
without it, trophies still unlock and show their icon.

## performance
- the default is 1280x720 at up to 60 fps. on the charger, 60 gives about 36–51 fps (42 on
  average) and 40 holds 36–40.
- **play on the charger.** on battery the console runs the CPU and GPU at half speed whatever the
  settings, and the game runs at about 22–25 fps. for battery play, set frame rate to 30.
- the first time you visit an area, its shaders are built while you play: "caching shaders" shows
  at the top right and you may see short stutters. later visits use the saved shaders.
- short hitches can happen when the game streams in a new part of the map, or waits on its own
  worker threads.
- the performance overlay (in the in-game menu) shows the frame rate, clocks and battery while
  you play.

## when something goes wrong
- the app doesn't start: check that your game folder holds the 1.09 game (its `eboot.bin` and
  `sce_sys/`), next to `bloodborne-ounce.nro`.
- "not enough memory", or in 0.1.0 a black screen after "applying patches": open the homebrew menu
  from a Switch 2 game. opened from some other games, it gets less memory than Bloodborne needs.
- the app closes right at start: go back to the HOME menu, open the homebrew menu again and
  start it again.
- low frame rate: check the console is charging, and try a lower render resolution.
- for a bug report, include the newest files in `logs/` and say what you were doing. logs hold no
  account details.

## how it works
a PS4 game is x86-64 code that calls the PS4's system libraries and draws with AMD's GCN GPU. the
Switch 2 has an ARM CPU and an NVIDIA GPU, so every part is replaced:

- **the game's code** is recompiled ahead of time: bbrecomp reads `eboot.bin` and writes each
  function out as C, which devkitA64's GCC compiles for the Switch 2's ARM cores. a few passes
  rewrite the C first (vector registers as NEON values, stack accesses as plain memory, direct
  calls, relaxed memory ordering where it is safe). code the recompiler leaves out runs in bbcpu,
  an x86-64 interpreter, so nothing is missing. because this C *is* the game's code, it is never
  shared: the builder makes it on each player's computer.
- **the PS4's system libraries** (kernel, file system, threads, saves, input, audio, network,
  trophies) are written for the Switch 2 in the runner, on libounce (the Switch 2's libnx).
- **graphics:** the game's GPU commands and GCN shaders go through shadPS4's video core, which
  translates the shaders to SPIR-V and draws with Vulkan, on OunceVK (Mesa's NVK driver for the
  Switch 2's GPU).
- **audio:** the game's ATRAC9 sound is decoded with LibAtrac9.
- **online:** the game's requests to its servers go to The Hunter's Dream (adapted from bbhost),
  through mbedTLS.
- **the launcher** and in-game menu are the port's own, drawn on the CPU (fonts: Cinzel and IM FELL
  English).
- **updates:** the app holds code made from your game, so it can't be downloaded whole. a release has
  patches instead: the port's new code, and how far the addresses in the rest moved. your app is
  checked against the patch by its SHA-256 first, and the new one before it replaces the old.

## building from source
for developers. players only need the builder.

### toolchains
- devkitPro with devkitA64, switch-tools, switch-zlib, switch-libpng and switch-mbedtls.
- the [ounce devkit](https://github.com/ouncebrew/ounce-devkit) (libounce, OunceVK and libkaihen),
  installed into the same `$DEVKITPRO`: install devkitPro's pacman, then run the devkit's
  `install.sh`. releases are built with version 20261117; its archive is on the devkit's
  [releases page](https://github.com/ouncebrew/ounce-devkit/releases/tag/devkit-20261117).
- CMake 3.24 or newer, Python 3.9 or newer, and clang.

every script reads `DEVKITPRO` (devkitPro's installer sets it) and writes only under `build/`.

### steps
1. the game library, from your own game (15–30 minutes):
   ```
   bash recomp/build-library.sh /path/to/game/eboot.bin
   ```
   it writes `build/recomp/libbbrecomp.a`. everything in `build/recomp` is made from the game:
   keep it to yourself.
2. the app:
   ```
   BB_LABEL=<version> BB_ICON=/path/to/icon.jpg BB_RECOMP_LIB_FILE=build/recomp/libbbrecomp.a bash build.sh
   ```
   it builds the renderer, the online module and the CPU library, then the app, and writes
   `build/bloodborne-ounce.nro`. `BB_ICON` is a 256x256 JPEG (optional). `BB_RECOMP=0` instead of
   `BB_RECOMP_LIB_FILE` builds an app with no game library, where the interpreter runs everything
   (slow, for testing).
3. a builder from your build, for others to use:
   ```
   python3 -I builder/make-kit.py
   ```
   it writes `build/release/bloodborne-ounce-builder-<version>.tar.gz`. it strips debug info from
   the prebuilt parts, refuses any part that holds recompiled game code, links once itself to
   record the expected code hash, and records the hashes of the generated C and objects.

   it also writes `build/release/bloodborne-ounce-base-<version>/`, which later versions' patches are
   made from. it holds game code: keep it, and keep it to yourself.
4. the files the launcher updates from, with a patch from each earlier version whose base folder you
   name:
   ```
   python3 -I builder/make-update.py --notes notes.txt build/release/bloodborne-ounce-base-<earlier version>
   ```
   it writes `build/release/update.txt`, which every release needs, and the patches it lists. upload
   them with the builder. it stops if a patch would hold game code, and checks that each one gives
   the new version byte for byte.
5. this source tree:
   ```
   python3 -I builder/make-source.py
   ```
   it writes `build/release/bloodborne-ounce-source-<version>.tar.gz`, and stops on anything
   game-derived or private.

### tests
- `bash runner/tests.sh`: the runner's host tests (loader, files, HLE, memory, sync, threads, updates).
- `bash online/tests.sh`: the online module's host tests, against servers on the same computer.
- `bash recomp/tests/fuzz.sh`: runs the recompiler's C for every distinct instruction encoding in
  the game against the interpreter. it needs step 1 first.
- `recomp/tests/vector-difftest.py`: checks the vector rewrite pass bit for bit on C straight from
  bbrecomp (usage in the file).

the game library is made from the function list in `recomp/lists/functions.txt` (64,272 functions
the game ran in testing), with `hot-stores.txt` and `hot-loads.txt` for two of the passes and
`frame-sites.txt` for the frame-rate hooks. these are offsets into the game's code, not code.

## where things are in the source
| path | what it is |
|---|---|
| `build.sh` | builds the app |
| `runner/` | the runner: loader, PS4 system libraries, launcher, in-game menu, config, saves, trophies |
| `runner/bootrun/` | the app's CMake project (NACP, icon, RomFS) and its entry point |
| `runner/bbcpu/` | bbcpu: the x86-64 interpreter and the runtime the recompiled code calls |
| `runner/runtime/` | the built-in patch file and the loader's image preparation |
| `runner/release/` | licences, trophy icons, the port's cheat and patch files |
| `renderer/` | the renderer: shadPS4's video core and shader recompiler (`shadps4/`), the port's GPU layer (`shim/`, `layer/`, `cp/`, `games/`) and Switch 2 glue (`bridge/`, `compat/`) |
| `online/` | the online module (The Hunter's Dream), `bbnet20/` adapted from bbhost, and the updater's downloads (`update/`) |
| `recomp/` | the C rewrite passes, the function lists and `build-library.sh` |
| `recomp/bloodborne-recomp/` | bbrecomp, the static recompiler, and the game's function names (`annotations/`) |
| `builder/` | `make-kit.py`, `make-update.py`, `make-source.py` and the player's `build-nro.sh` (`kit/`) |
| `third_party/` | the libraries the build compiles or reads, each with its licence |
| `docs/` | screenshots |

## credits
- [shadPS4](https://github.com/shadps4-emu/shadPS4): the video core and shader recompiler, sceHttp
  and sceSsl, trophy grade icons and the cheat and patch formats.
- [bloodborne-native](https://github.com/bloodborne-native): bbcpu, bbrecomp and the Bloodborne on
  Apple Silicon work this port grew from.
- [bbport](https://github.com/deadinside28/bloodborne_pc): the eboot reader (`ps4elf.py`) and the
  account linking flow.
- [bbhost](https://github.com/droogie/bbhost) and [The Hunter's Dream](https://thehuntersdream.com):
  online play.
- the [macOS port](https://github.com/Wooloomooloo2/bloodborne_mac_port): the online session filter
  and hardening, and the co-op handshake by noelmiller
  ([PR 153](https://github.com/Wooloomooloo2/bloodborne_mac_port/pull/153)) and byebyevlad
  ([PR 165](https://github.com/Wooloomooloo2/bloodborne_mac_port/pull/165)).
- [Zydis](https://github.com/zyantific/zydis), [LibAtrac9](https://github.com/Thealexbarney/LibAtrac9),
  [SDL](https://github.com/libsdl-org/SDL), the [ounce devkit](https://github.com/ouncebrew/ounce-devkit)
  (libounce, OunceVK, libkaihen), [Mesa](https://mesa3d.org) (OunceVK),
  [libnx](https://github.com/switchbrew/libnx) (libounce), mbedTLS, zlib, libpng, miniz, xxHash,
  robin-map, Vulkan Memory Allocator, Boost, fmt, magic_enum, sirit, half, cpp-httplib,
  nlohmann/json and mimalloc.
- Zacksly's button icons (CC BY 3.0), and the Cinzel and IM FELL English fonts (SIL OFL).

## licence
the app is GPL-3.0-or-later (`LICENSE`), because its online module is. each part keeps its own
licence, in its folder; the builder's `licenses/` has them all. Bloodborne is © Sony Interactive
Entertainment; no part of the game is in this project.
