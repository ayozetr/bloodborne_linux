# Achievements (RecompAchievements)

[RecompAchievements](https://recompachievements.org/) keeps achievements for PC recomps and
native ports on your account there. The port has a set of its own,
[bbport: Bloodborne](https://recompachievements.org/games/bbport-pc). When it is on, the
trophies the game unlocks also earn those achievements.

It is **off by default**, and nothing is sent until you turn it on and link an account.

## Turning it on

1. Make an account on [recompachievements.org](https://recompachievements.org/) and confirm its
   email.
2. In the launcher, open **Trophies → RecompAchievements → Account → Link**. The launcher opens
   the website with a short code filled in. Approve it there, and the row says **Linked**.
3. Turn on **Earn achievements**, then play.

You only link once. The link is kept in the user folder (`user/recompachievements`), so each save
profile links its own account. **Unlink** in the same row signs the port out and asks the
website to forget it. You can also revoke it on the website.

If the row says **Not available in this build**, the build you run has no RecompAchievements
key. Self-built copies don't, and play without achievements.

## What earns what

Every trophy of the base game except the platinum earns one achievement. Each of the three
endings also earns `HUNT_ENDED`. The Old Hunters' trophies have no
achievements yet.

Three achievements of the set have no trophy behind them. `FIRST_DREAM` is earned when your
character is in the Hunter's Dream (also on a save that is past it). The other two come from the
character's save, read each time the game saves while you play: `FIRST_WEAPON_UPGRADE` once a
weapon you carry or keep in storage is at +1 or more, and `FIRST_CHALICE_DUNGEON` once you hold a
chalice that only a Chalice Dungeon's last boss gives (the Central Pthumeru Chalice, for the
first one). A save already past either point earns it in its first session.

Trophies the game unlocked **before** you linked the account, or while achievements were off,
are sent at the start of your next session, but only those you don't have on the website yet.
Trophies you marked by hand on the Trophies page (earned on a PS4) are never sent.

## Hardcore and softcore

The website counts an unlock as **hardcore** when it comes from a registered release build with
no assist options on. Otherwise it counts as **softcore**: a self-built copy, a build that isn't
a release, or play while the website couldn't be reached.

The port reports its frame rate setting (above 30 FPS or not) at the start of each session. The
website decides how each setting counts.

Unlocks never wait for the network. Without a connection they are kept on disk and sent the next
time the game can reach the website.

## What is sent

- When you link: the device name ("Linux PC" or "Steam Deck"), shown to you when you approve.
- Each session: when it started and ended, the port's version and the SDK's, the system
  (Linux) and processor architecture (x86_64), the frame rate setting, and a fingerprint
  (SHA-256) of the port's GPU library (`libbbgpu.so`, the port's own code), which tells a
  registered release apart.
- Each unlock: the achievement's name and when it happened.

## In the log

The game's log (see [Getting a log](logs.md)) shows lines starting with `Achievements:`:

| Line | Meaning |
|---|---|
| `on`, `session started, hardcore` | Working. |
| `session started, softcore (…)` | Working; the reason in brackets is why the website counts these unlocks as softcore. |
| `no account linked … off` | Link an account in the launcher first. |
| `this build has no RecompAchievements game key: off` | A self-built copy: no achievements. |
| `no session: confirm the account's email …` | Confirm your email on the website. |
| `the account's link was revoked on the website …` | Link again in the launcher. |
| `BOSS_GASCOIGNE unlocked (hardcore)` | An achievement recorded. `already earned` means you had it. |
| `completion medal now gold (...)` | That unlock earned or raised your medal for the game: silver, gold or platinum. |

## For developers

The SDK is `librecompachievements` 1.1.0 (MIT OR Apache-2.0), a submodule in
`gpu/third_party/librecompachievements`, linked statically into the GPU library.

- `gpu/rca/achievement_map.h`: which trophy earns which achievement (checked by
  `tests/test_rca_map.c`).
- `gpu/shim/bbport_rca.cpp`: the game's side, on a thread of its own. The runtime hands it every
  trophy unlock (`src/runtime_services.c`).
- `gpu/rca/bb_rca.c`: `bb-rca status|link|unlink --user DIR`, the launcher's account link.

The game's ID (`bbport-pc` on the platform) is in `gpu/rca/rca_setup.h`. Its key goes only into
release builds and **is never committed**: keep it in a file outside the checkout and name it in
`BB_RCA_GAME_KEY_FILE`, which `build.sh` reads (and `packaging/appimage-in-arch.sh` mounts into
its container):

```sh
BB_RCA_GAME_KEY_FILE=~/secret/rca_game_key bash packaging/appimage-in-arch.sh
```

Without it `build.sh` clears the key, so an ordinary build never keeps one. The *AppImage*
workflow takes it from the repository secret `RCA_GAME_KEY`.

The platform tells an official build apart by the SHA-256 of `libbbgpu.so` (not of the
executable: in the AppImage that is sharun's loader, the same in every release). For each release,
register in the developer portal (Verified builds, linux, x86_64) the hash of the one inside the
AppImage. `packaging/appimage-in-arch.sh` prints it at the end; from a finished AppImage:

```sh
./Bloodborne-bbport-x86_64.AppImage --appimage-extract >/dev/null
sha256sum squashfs-root/lib/src/out/gpu/libbbgpu.so
```

The game's log names the file it reports (`Achievements: this build is identified by …`). To test without them, run the SDK's mock server
(`gpu/third_party/librecompachievements/tools/mock-server/mock_server.py`) and set:

```sh
BB_RCA_API_URL=http://127.0.0.1:<port> BB_RCA_GAME_ID=<the mock's game ID> \
BB_RCA_GAME_KEY=<the mock's example key> BB_RCA_ACHIEVEMENTS=1
```

The mock only knows its own test achievements, so a copy of it with this set's names is needed
to see unlocks accepted. `BB_RCA_TEST=14,1` hands those trophies over once at start, as if the
game had unlocked them.
