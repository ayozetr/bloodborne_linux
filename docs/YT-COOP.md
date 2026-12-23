# Yharnam Together's seamless co-op in this port

Status: **work in progress, branch `feat/yt-coop`**. Nothing here is in a release yet.

[Yharnam Together](https://github.com/Amanises-Yharnam-Together/BBSC-Yharnam-Together) (YT) is a
seamless co-op for Bloodborne in the spirit of Elden Ring Seamless Co-op: teams of up to five, one
shared world on a server one of the players runs, no bells or Insight. It is written for the
Windows "Bloodborne PC" port (Supermedo / AdrianCsT, a bbport 0.4–0.5 with shadPS4's renderer);
Rijaak keeps its Linux and Steam Deck build
([Rijaak/BBSC---Linux-and-Steamdeck](https://github.com/Rijaak/BBSC---Linux-and-Steamdeck)).

This port carries YT's co-op on its own engine (bbport 0.7) so that its players can join YT
players on Windows, Linux and the Deck. The aim is the **same protocol and the same co-op
version** as YT's releases: a game of this port and one of YT's own build play together.

## How it fits together

```
bb-probe (runtime, src/)          libbbgpu.so (renderer, overlay)
   │  BB_ONLINE=1, BB_NET_MODULE=…/libbbnetyt.so
   ▼
libbbnetyt.so  (gpu/bbnetyt/, loaded instead of libbbnet20.so)
   ├─ vendor/      YT's sources, unchanged (tools/yt_vendor.py)
   │    ├─ emulator/src/core/libraries/{network,np}, shadnet/   the PS4 network and PSN libraries
   │    │                                                       (YT's shadp2p fork: server link,
   │    │                                                       RPC tunnel, link crypto)
   │    ├─ emulator/src/core/bloodborne_*.cpp                   the co-op's game code (~57k lines)
   │    ├─ server/coop/*                                        files shared with the co-op server
   │    └─ bbport/gpu/bbcoop/, bbcoop.h                         YT's port glue (bbcoop_* C API)
   ├─ include/     this port's stand-ins for the rest of shadPS4 (taken from gpu/bbnet20's)
   └─ bbnet_glue.cpp   the bbnet ABI (gpu/bbnet20/bbnet.h): registration, bbnet_image_ready
```

- **The module.** `libbbnetyt.so` speaks the same ABI as `libbbnet20.so` (`bbnet_init`,
  `bbnet_resolve`, `bbnet_image_ready`, `bbnet_start`), so the runtime loads it like any online
  module (`src/runtime_net.c`). It is built when the online module's libraries are there
  (`gpu/CMakeLists.txt`, `build.sh`).
- **Registration** (`bbnet_init`): YT's network and NP libraries, the list YT's own glue registers
  (`bbport/gpu/bbnet/bbnet_glue.cpp` there). YT's NP manager starts the shadNet session when it is
  registered, so `bbnet_start` does nothing (bbnet20 starts it there).
- **Installation** (`bbnet_image_ready`): for Bloodborne only. The game's code mappings are made
  writable (YT's loader installs the co-op before it protects the image, this one after; the co-op
  also turns some patches on and off while the game runs), 1 MiB of executable memory in the
  loader's low region is taken for the hooks' trampolines (within 2 GiB of the image), and
  `bbcoop_install` does the rest: YT's 211 sites (51 byte patches, 134 hooks, 26 checked calls,
  `bloodborne_patch_sites.h`), each byte-checked against the 1.09 executable. YT's code itself
  does nothing without `SHADPS4_BLOODBORNE_SEAMLESS_COOP=1`.
- **Addresses.** YT and this port both run the game's own code at image base + eboot offset, so
  YT's fixed 1.09 offsets need no change.
- **40-bit pointers.** PS4 code keeps pointers in 40-bit fields, and the co-op hands the game
  pointers to its own static data (the party list's texts). The module is linked at
  `0x300000000` (`-Ttext-segment`), under the loader's low region; YT links its `libbbgpu.so`
  at `0x200000000` for the same reason. A module at `0x7f…` shows placeholders in the party HUD.
- **Exports.** The module is built with hidden symbols; `include/bbcoop.h` exports YT's `bbcoop_*`
  C API (92 functions) so the renderer and the runtime can find them with `dlsym`.
- **The bridge.** YT's UI calls the co-op's C API by name. In this port the UI is in the GPU
  library and the co-op in the module, which the runtime opens only for online play, so
  `gpu/shim/bbport_coop_bridge.cpp` (written by `tools/yt_bridge.py` from `bbcoop.h`) gives the GPU
  library every `bbcoop_*` name (hidden): the first call finds the module's function with `dlsym`
  (the module the runtime loaded, `BB_NET_MODULE`, asked again until it is there); without the
  module it does nothing and returns zero, as the co-op off. YT's UI code can then be taken
  unchanged.
- **The screens.** YT draws its co-op screens in its one overlay file, beside its own settings
  menu. `tools/yt_ui.py` cuts the parts this port draws out of the vendored copy
  (`vendor/bbport/gpu/shim/bbport_overlay.cpp`) by their namespaces, unchanged, into
  `gpu/shim/yt/yt_overlay_parts.inc`: the co-op art and the game's menu art (`CoopArt`,
  `MenuArt`), the menus' look (`Ui` up to its settings menu), and the screens from `Team` to
  `Invasion`, then `TeamTravel`. A change this port must make inside them goes in
  `gpu/shim/yt/yt_overlay.patch` (none yet), applied after the cut.
  `gpu/shim/bbport_yt_overlay.cpp` includes them in its own namespace, gives them what they found
  around them in YT's overlay, and runs them as YT's `Visible()` and `Render()` did:
  - YT's settings (`BbSettings`), by the same names, shadowing this port's inside that file: the
    menus' language follows this port's menu by its code (YT's translations of its texts, its
    `bbport_menu_texts.inc`, in every language this port's menu has); the co-op's own choices
    come from this port's settings.
  - The co-op's settings: bbport.ini under YT's own keys and defaults (`compass`,
    `compass_position`, `bloodstains`, `team_pings`, `ping_key`, `free_camera`, `map_fog`,
    `map_3d` with off and prerendered only), in a Co-op
    section of this port's menu shown only with the co-op on (`BbYtOverlay::Settings`), worded
    with YT's texts and their translations. F7 takes the free camera when it is allowed; the ping
    key pings where the camera aims. `BB_COOP_PING_KEY` overrides the key.
  - The sign-in problem's words (YT's `BbGameMenu::SignInNotice`), the serif and Thai fonts,
    the art (`coop_art.bin`, `party_icons.bin`, embedded), and YT's helpers compiled from the
    vendored copy as they are (`bbport_game_art.cpp`, `bbport_coop_art.cpp`,
    `bbport_party_icons.cpp`, `bbport_prompts.cpp`).
  - This port's overlay (`gpu/shim/bbport_overlay.cpp`) calls it: `Read` in `Visible()`, the
    textures before `NewFrame`, `Draw` before its own menu (which draws over the screens); a
    screen with something to choose takes the keys, pad and mouse as the menu does, holds the
    game's input and shows the cursor. ImGui's own keyboard and pad navigation is off while a
    co-op screen has them (YT's screens move their focus themselves; with it on, Enter took the
    team screen's search box). The ImGui backend keeps 256 texture sets with the co-op on (16
    without), as YT's overlay does.
  - The map screen (YT's `Map`): M in the world, or the game's own map button, opens it; M,
    Escape or Circle shut it. Its area pictures and the lamps' and areas' names come from the
    game's files (YT's `bbport_map_art.cpp`, `bbport_map_collision.cpp`, `bbport_map_charts.cpp`),
    drawn by a worker thread and kept in `user/map/` (about 100 MB once every area is drawn).
    - `tools/yt_ui.py` copies those three into `gpu/shim/yt/yt_map_*` with their namespace
      `BbMapArt` renamed `BbYtMapArt` (the Hunter's Atlas has its own `BbMapArt`), the
      menus' language from this port, and the game's files found whatever the case of their
      folders (this dump has `map/mapstudio`, YT asks for `map/MapStudio`). The names they need
      come from YT's `bbport_save_editor_items.cpp` (the game's text), compiled as it is.
    - M goes to the co-op's map before the Hunter's Atlas (`BbYtOverlay::TakesMapKey`): with the
      co-op on, the Atlas needs its other key (F9 or F10, its own setting).
    - This port's overlay hands the letters, `-` and `=` to ImGui too (`KeyFromSdl`): the map
      reads them (WASD moves it, Q and E change the area, C centres on the player, F the floors,
      V the 3D view, Z and X turn it, `=` and `-` zoom).
    - With the fog on (the default) the map shows only what the character has walked near; a
      character just arrived sees its lamps on black.
    - Not in this port: the live 3D view (YT's `bbport_map_3d.cpp`, its own Vulkan pass): the
      setting offers off and prerendered, and `BbMap3d` is a stub that has nothing to draw.
  - The party's portraits (on the compass's and the map's markers): the module has the game draw
    this character's status page model off-screen when its outfit has no portrait yet, and this
    port's texture cache reads that 560x768 target back (`TextureCache::NotePortraitTexture`, YT's
    `CaptureStatusModel`: when it is drawn as a render target and when the status page samples
    it, at most twice a second) and hands it to `bbcoop_portrait_model`. The module keeps it in
    `user/portraits/` and sends it to the party. Checked: the hunter's 128x128 portrait made and
    kept on the first entry into the world.
  - Nothing of it runs without the co-op (`BB_NET_BACKEND=yt` with
    `SHADPS4_BLOODBORNE_SEAMLESS_COOP=1`, read once by the texture cache too).
  - The party HUD: YT's `scripts/hud_patch.py` (vendored with its icons) patches the HUD movie
    the layers would show (`menu/fe.gfx`, the game's or a HUD mod's) with the party list in the
    game's own tags, its icons, the members' face slots, the party prompt and the YOU ARE DOWN
    banner, and lays it over every layer (`scripts/mods.py --party-hud`, from `run.sh` with the
    co-op on; `BB_PARTY_HUD=0` leaves the HUD as it is and the overlay draws the list). A HUD it
    cannot patch leaves the game as it was, with a note. Checked: the module finds the list (4
    tags, icons, portraits), the prompt and the banner in it, and the HUD looks as before.
  - The faces: the face slots are textures of one placeholder colour each; this port's texture
    cache knows them by it and uploads the member's picture in their place, round, at the size the
    screen shows (`TextureCache::RefreshPortraitSlot`, YT's, with its `bbport_portraits.cpp`
    compiled as it is), and again when the picture or the screen's size changes. Not with
    `texture_quality` leaving levels out. Not seen yet: it needs a second player.
  - The pad: `bbgpu_coop_pad` (the GPU library, through the bridge) makes YT's `runtime_pad.c`
    calls on the pad the game reads, from this port's `src/runtime_pad/sample.c` (both readers,
    with Hunter's Atlas on or off): party death (a downed player keeps only the menu and the
    camera; the attacks that revive), the free camera's pad (Square with L3 held), the party's
    cutscene vote on Options, the cutscene that skips under the team's loading screen and the game's
    page that goes back under a closed team screen (both while the overlay holds the input too).
    `bbgpu_coop_camera_mouse` gives the mouse to a co-op camera (spectating, the free camera) before
    the game's. Checked: the hunter still walks; the rest needs a party.
  - Not yet: the touchpad's gestures (YT's: held opens the map, a double tap pings; this port's
    touchpad and the Hunter's Atlas's chord use it already), the controls' key names (YT's controls are not this port's: the screens show the game's key guide
    icons), the HUD's shift to the frame's edges.

### What this port adds for it

| Where | What | Why |
| --- | --- | --- |
| `src/runtime_memory/gpu_traps.c` | `runtime_memory_protection` | YT's `MemoryManager::QueryProtection` (`bbcoop/memory.cpp`): the mapping holding an address, with its start, end and PS4 protection, in the PS4 range or the low region (the image). YT's runtime has the same call. `runtime_memory_generation` was already there. |
| `src/runtime_services.c` | `runtime_trophy_unlock_from_party` | A trophy a teammate earned. Only logged, as in YT: neither 0.7's trophy history nor RecompAchievements count a trophy this game did not earn. |
| `gpu/common/io_file.h` | `IOFile::Seek` | YT's `param.sfo` reader (`core/file_format/psf.cpp`). |
| `gpu/bbnetyt/include/` | shadPS4 stand-ins | Copies of `gpu/bbnet20/include` and `compat`, with what YT's code needs on top: `core/memory.h` (YT's declarations), `common/memory_patcher.h` (declarations only; YT's `coop.cpp` defines them), `core/emulator_settings.h` (`GetShadNetServerKey`, `BB_SHADNET_SERVER_KEY`), `common/logging/log.h` (`LOG_NOTICE`, `LOG_INFO_ON` over this port's log). |

YT's co-op logs through this port's GPU log: `BB_GPU_LOG=info` shows its lines (`Run: Revision`,
`Co-op features: N/67 on`, the team lobby, the packet link).

### The build check on join

Each game tells the server and its peers its build as a fingerprint
(`server/coop/build_fingerprint.h`). Only two fields refuse a game: the co-op **version** and the
co-op **protocol** (`CoopFrameProtocol`). The others (`revision`, `eboot`, `events`, `patches`,
`pbin`, settings) only warn the player that their installation differs. This port's build differs
in revision and patches, so it links with a warning, as long as its YT sources are the release the
others run. That is why the vendor copy must follow YT's releases.

## Updating to a new Yharnam Together release

1. Get the release's sources at its tag (the Linux repository follows the Windows one and has the
   same co-op code):
   ```sh
   git clone --depth 1 --branch v1.5.0.5.6 https://github.com/Rijaak/BBSC---Linux-and-Steamdeck.git /tmp/yt
   ```
   Only read it: nothing from it is built or run outside this module.
2. Copy it in: `python3 -I tools/yt_vendor.py /tmp/yt`. The script takes the sources YT's own port
   build compiles into its co-op library and every header they include, keeps their paths, records
   the tag and commit in `gpu/bbnetyt/vendor/VENDOR.txt`, and prints the files that came and went.
   `--dry-run` only prints.
3. Read what changed: `git diff --stat gpu/bbnetyt/vendor`, then the diff of
   `vendor/bbport/gpu/bbcoop/` (YT's glue), `vendor/bbport/gpu/bbcoop.h` (the C API the renderer
   uses) and `vendor/bbport/gpu/shim/` (YT's own stand-ins: a change there may need the same change
   in `gpu/bbnetyt/include/`).
4. Build: `bash build.sh`. A compile error is almost always a stand-in in `include/` that YT changed
   on its side: compare it with its counterpart under `vendor/bbport/gpu/shim/` or
   `vendor/bbport/gpu/shadps4/`. **After adding a header to `include/` that shadows one in
   `vendor/`, delete the module's objects** (`find out/gpu/bbnetyt -name '*.o' -delete`): ninja's
   dependency files still name the old header and would not rebuild.
5. Check what the module needs from the rest of the port:
   ```sh
   nm -D --undefined-only out/gpu/libbbnetyt.so
   ```
   A new `runtime_*` or `bbgpu_*` call needs its counterpart in `src/` or `gpu/`, as in the table
   above (YT's own is in its `bbport/src/` or `bbport/gpu/`).
6. Run it (below) and check `Co-op features: N/M on` in the log: a site YT moved or added that this
   port's own patches overlap shows there.
7. Regenerate the GPU library's bridge to the co-op API: `python3 tools/yt_bridge.py`
   (`tests/test_yt_bridge.py` fails while it is out of date with `bbcoop.h`).
8. Cut the screens again: `python3 tools/yt_ui.py` (the same test fails while they are out of
   date). If YT renamed a namespace the script names it; if `yt_overlay.patch` no longer applies,
   redo its change on the new code. Then build: a screen that calls something new of YT's overlay
   (a setting, a helper of its own) fails to compile in `bbport_yt_overlay.cpp`, and the stand-in
   goes there. Check the team screen in the game (below).

## The co-op event files

YT plays with copies of the game's map event files changed for a party: a guest finishes boss
events (their loot, trophies and progress flags), runs the death and Hunter's Dream events, sees
and enters boss fogs first, opens the chalice dungeons' doors and picks up its own copy of some
items. YT's launcher makes them from the player's own game with its
`tools/re/party_boss_events.py` (vendored as it is, `gpu/bbnetyt/vendor/tools/re/`); its docstring
says what each change is and why.

- `scripts/yt_coop_events.py`, from `run.sh` with the co-op on: the patcher run once on the game's
  own `dvdroot_ps4/event` (whatever the case of its names) into
  `<data>/out/yt-events/events-<key>/dvdroot_ps4/event`, the key made from the patcher and the
  game's event files; a layer under the player's mods, as the field of view's and the gestures
  menu's are. A new patcher or other event files make them again and drop the old ones.
- The patcher needs the 1.09 files. If it refuses them, the game keeps its own events, and the
  launch says so.
- Checked on this PC's EU dump (CUSA00900, 01.09; YT tests on CUSA03173): 19 files, 314 changes,
  and the module's log line reads them (`event files 26509cd91feecb0f`).
- Every player of a party must play with the same changes. The module tells its peers a hash of
  the files' bytes and logs a line when theirs differs; it refuses nothing. The bytes depend on
  the zlib that packed them: a Python with zlib-ng (this PC's, CachyOS) packs them otherwise than
  YT's Windows build (its Linux fork notes the same), so that line can show between a player of
  this port and a YT player whose events are the same.

## The server

Yharnam Together's co-op needs its own server (shadNet, C++/Qt 6.8, `server/` in YT's repository);
this port's online servers (The Hunter's Dream, BBSC's) do not speak its co-op. Its launcher ships
the key of a public one (`seamlesshunt.com`), which did not exist in DNS on 2026-12-15, so for now
a group hosts its own: `tools/yt_server.sh` builds YT's server with YT's own Dockerfile
(`server/hosting/Dockerfile`) at the tag in `vendor/VENDOR.txt`, so it always matches the co-op
built in here, and runs it.

```sh
tools/yt_server.sh build   # once per YT release: downloads Ubuntu, Qt and the sources (a few GB)
tools/yt_server.sh start   # prints the players' BB_SHADNET_SERVER, BB_SHADNET_WEBAPI and server key
tools/yt_server.sh stop
```

- Not a public server (`Hosted=false`): a game's account is made the first time it signs in,
  as YT's own launcher hosts it.
- The server is told the release (`BB_RELEASE_VERSION`), and the module says the same one by
  default (`BB_YT_RELEASE` from `VENDOR.txt`, `bbnet_glue.cpp`): a YT server refuses a game of
  another version or co-op protocol, and `dev` would be refused by any release.
- Its address for the games' HTTP services is `BB_YT_SERVER_ADDRESS` (default: the PC's first
  IPv4 address). Players need 31314/udp, 31315/tcp and 20443/tcp open to it.
- Its data (accounts, worlds, `link_key.bin`, the key the players pin) is in the Docker volume
  `bbport-yt-shadnet`; deleting the volume makes a new key, which every player must take again.
- After a YT update: `tools/yt_server.sh build` again (a new tag, a new image).

## Running it

**From the launcher:** Multiplayer → Online → shadNet server → **Yharnam Together** (offered when
the build has `libbbnetyt.so`), the server's address (`host`, or `host:port` when it is not
31314) and the key its host gave (`tools/yt_server.sh start` prints both), then an online ID and a
password: the server makes the account at the first sign-in. The connection test is shadNet's and
is off for it; BBSC's settings hide, since the two co-ops patch the same bells.
`scripts/online.py` (`environment`, kind `yt`) turns that into the variables below.

**By hand:**

```sh
BB_GPU_LOG=info BB_ONLINE=1 BB_NET_BACKEND=yt \
BB_SHADNET_SERVER=<host>:31314 BB_SHADNET_SERVER_KEY=<key> \
BB_SHADNET_NPID=<id> BB_SHADNET_PASSWORD=<secret> \
bash run.sh
```

- `BB_NET_BACKEND=yt` is what chooses this co-op: `run.sh` then sets
  `SHADPS4_BLOODBORNE_SEAMLESS_COOP=1` (YT's code runs only with it) and drops BBSC.
  `SHADPS4_BLOODBORNE_SEAMLESS_COOP=1` alone is the shadNet module's WebAPI summons on an own
  server (the launcher's own server with seamless summons): it loads none of YT's module, event
  files, party HUD or screens.
- With the co-op on, `run.sh` loads `libbbnetyt.so` (from source `out/gpu/`, packaged `bin/gpu/`),
  or the one beside the `libbbnet20.so` a package hands over in `BB_NET_MODULE` (the AppImage's
  `share/bbport/net/`, the Linux folder's `online/`). `BB_NET_MODULE` naming another file wins.
- `<host>:31314` is the server's link (UDP); the WebAPI defaults to `http://<host>:31315`.
- With the co-op on, `run.sh` points the game's own server (`ss.info`,
  its services, on 20443) at the same host (`BB_COMMUNITY_SERVER`, `scripts/online.py`): YT's
  server answers it too.
- The id and secret are the player's own on that server, made the first time it signs in (YT's
  launcher makes `p` + 14 hex digits and 32 hex digits once per install).

At its start the co-op copies the save folder to `user/save-backups/<date-time>/`.

## Status and what is left

Phase 1 (done): YT's sources in, the module built, loaded and installed in the game. In a test
without a server: 1399 network and PSN functions registered, `Co-op features: 66/67 on` (the one
off, map item sync, is off by YT's own design while its channel table is in), the co-op server world and the team lobby start, and the title
waits for the team screen.

Phase 2 (done): the team screen, the team loading screen, the party list, the compass, the pings,
the cutscene vote, invasions, the free camera's line and the travel question, drawn by this port's
overlay. In a test without a server: after the game's "not signed in" notice, Continue opens the
team screen in the menus' language with YT's art ("Connecting to the co-op server…", five free
places, the buttons that need the server greyed out); its search box takes the mouse and typing,
and Begin the hunt loads the character into its own world.

Phase 3 (done): YT's own server for a host (`tools/yt_server.sh`, above), and the release the
game tells it. Checked on this PC: the server built from the 1.5.0.5.4 tag (its image 255 MB) asks
games for `version=1.5.0.5.4;protocol=9`; the game linked with its key, its account was made at the
first sign-in, `ss.info` came from the server, and the team screen showed "No team: make one or
accept an invitation" with its buttons on. Make a team gave a team code and its leader ready; the
arrows moved the focus over the buttons; Begin the hunt took the team into the Hunter's Dream with
the world following the server's log. Join by code opened this port's on-screen keyboard.

Next:

1. **The rest of YT's UI.** The map's live 3D view, the touchpad's gestures (`bbcoop_party_death_pad`) and its HUD
   patch (`scripts/hud_patch.py` there), the duel and trade menus (`bbport_trade_menu.cpp`) and its
   game menu pages (`bbport_game_menu.cpp`, which also words the game's own "not signed in" box).
2. **Packaging, to check on the next CI build.** `libbbnetyt.so`, the event and party HUD
   patchers (with YT's licence and VENDOR.txt) go into the AppImage (`packaging/appimage-sharun.sh`, the release's;
   `appimage.sh` and `default.nix`, the Nix one) and the Linux folder (`online/`), when the build
   made the module. Not built nor run here yet.
3. **Launcher.** Done: the server, its key and the account on the Online page (above). Left: a
   button that starts `tools/yt_server.sh`'s server for the host, the worlds list and YT's
   tunnel. YT's tunnel is its launcher's
   (`bbport/launcher/bbport_tunnel.py`, not vendored): take it from 1.5.0.5.6 or later, which carries
   the game's large link packets in pieces (a third hunter's armour went missing without) and sends
   no empty datagrams.
4. **Checks against this port's own patches**: this port's own free camera (Game effects,
   Cross + L3) beside YT's, the L3 run-jump, the game menu's hooks, the frame
   rate hooks, the kit restore (`gpu/games/bloodborne_kit_restore.cpp`, which undoes BBSC's kit),
   and BBSC itself: YT and BBSC patch the same sites (the bells), so a game runs one or the other.
5. **A real game** with a second player (another PC, or a YT player on Windows or Linux) on such a
   server: so far one game alone has been on it.

## Licensing

YT's co-op, its network libraries and its server files are GPL-2.0-or-later (shadPS4 Emulator
Project, shadNet Project, CLS_AMG and the YT contributors), with their original notices in
`gpu/bbnetyt/vendor/`; `vendor/LICENSE` is YT's GPL-2.0 text. `server/coop/monocypher` is
BSD-2-Clause; the Thai font (`bbport/gpu/third_party/fonts/NotoSansThai-Overlay.ttf`) is SIL OFL 1.1
(its licence beside it). This port's files around them are GPL-2.0-or-later like the rest of bbport; the
fork as a whole is GPL-3.0-or-later (`NOTICE`).
