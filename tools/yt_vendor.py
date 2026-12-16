#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2026 bbport contributors
# SPDX-License-Identifier: GPL-2.0-or-later
"""Copy Yharnam Together's co-op sources into gpu/bbnetyt/vendor (docs/YT-COOP.md).

    python3 -I tools/yt_vendor.py /path/to/yt-checkout [--dry-run]

The checkout is a clone of Yharnam Together at a release tag (the Linux one,
github.com/Rijaak/BBSC---Linux-and-Steamdeck, or the Windows one it follows). Only files are
read from it; nothing in it is built or run.

What is copied: the sources Yharnam Together's own port build puts in its co-op library
(bbport/gpu/CMakeLists.txt: the emulator's network and NP libraries, shadNet, the
bloodborne_* co-op code, the shared server/coop files, bbport/gpu/bbcoop) and every header
they include from the checkout, found the way its build finds them. Their port's own shims
(bbport/gpu/shim, bbport/gpu/shadps4) come too, as the reference for ours in
gpu/bbnetyt/include: they are not on the include path. Every file keeps its path in the
checkout, unchanged; vendor/VENDOR.txt records the tag, the commit and the file list, and
the files that left or arrived since the last copy are printed, so an update is: run this,
build, read the diff of vendor/ (git diff --stat gpu/bbnetyt/vendor).
"""
import argparse
import os
import re
import shutil
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
VENDOR = os.path.join(ROOT, "gpu", "bbnetyt", "vendor")
EXCLUDED = re.compile(r"np_trophy|trophy_ui|np_sns_facebook_dialog|np_profile_dialog/|np_commerce/")
INCLUDE = re.compile(r'^\s*#\s*include\s*[<"]([^>"]+)[>"]', re.M)
# Not copied: a single-header library this repository already has (gpu/third_party/httplib).
SKIP = ("bbport/gpu/third_party/",)
# Copied whole, beside the closure: the server's message definitions, compiled by protoc.
EXTRA = ("server/src/shadnet.proto", "server/coop/coop.proto", "LICENSE",
         # The co-op's map event files, made from the player's own game (scripts/yt_coop_events.py).
         "tools/re/party_boss_events.py",
         # The party HUD: the game's HUD movie with the party list, its icons and the faces' slots
         # (scripts/mods.py --party-hud).
         "bbport/scripts/hud_patch.py", "bbport/scripts/party_hud_icons.bin")
# The co-op's UI, which this port's GPU library draws (gpu/shim/bbport_yt_overlay.cpp): Yharnam
# Together's overlay (the reference the port's copy follows: tools/yt_ui.py compares it with a new
# release's), its self-contained helpers (compiled as they are), its menus' translations, its art
# and its Thai font.
UI = ("bbport/gpu/shim/bbport_overlay.cpp", "bbport/gpu/shim/bbport_overlay.h",
      "bbport/gpu/shim/bbport_game_art.cpp", "bbport/gpu/shim/bbport_game_art.h",
      "bbport/gpu/shim/bbport_coop_art.cpp", "bbport/gpu/shim/bbport_coop_art.h",
      "bbport/gpu/shim/bbport_party_icons.cpp", "bbport/gpu/shim/bbport_party_icons.h",
      "bbport/gpu/shim/bbport_prompts.cpp", "bbport/gpu/shim/bbport_prompts.h",
      "bbport/gpu/shim/bbport_prompt_sets.h", "bbport/gpu/shim/bbport_key_guide.h",
      "bbport/gpu/shim/bbport_menu_focus.h", "bbport/gpu/shim/bbport_overlay_input.h",
      "bbport/gpu/shim/bbport_party_layout.h", "bbport/gpu/shim/bbport_menu_texts.inc",
      # The map screen: its area pictures and names from the game's files (tools/yt_ui.py makes
      # this port's copies of the first two, renamed beside the Hunter's Atlas's own BbMapArt).
      "bbport/gpu/shim/bbport_map_art.cpp", "bbport/gpu/shim/bbport_map_art.h",
      "bbport/gpu/shim/bbport_map_collision.cpp",
      "bbport/gpu/shim/bbport_map_charts.cpp", "bbport/gpu/shim/bbport_map_charts.h",
      "bbport/gpu/shim/bbport_save_editor.h", "bbport/gpu/shim/bbport_save_editor_items.cpp",
      # The party list's faces in the texture cache (its placeholders, the pictures' mips).
      "bbport/gpu/shim/bbport_portraits.cpp", "bbport/gpu/shim/bbport_portraits.h",
      "bbport/gpu/art/coop_art.bin", "bbport/gpu/art/party_icons.bin",
      "bbport/gpu/third_party/fonts/NotoSansThai-Overlay.ttf",
      "bbport/gpu/third_party/fonts/LICENSE-NotoSansThai.txt")


def sources(yt):
    gpu = os.path.join(yt, "bbport", "gpu")
    emu = os.path.join(yt, "emulator", "src")
    found = [os.path.join(gpu, "bbcoop", f) for f in os.listdir(os.path.join(gpu, "bbcoop"))
             if f.endswith(".cpp")]
    for sub in ("core/libraries/network", "core/libraries/np", "shadnet"):
        for top, _, files in os.walk(os.path.join(emu, sub)):
            found += [os.path.join(top, f) for f in files if f.endswith(".cpp")]
    found = [f for f in found if not EXCLUDED.search(f)]
    cmake = open(os.path.join(gpu, "CMakeLists.txt"), encoding="utf-8").read()
    found += [os.path.join(emu, m) for m in re.findall(r"\$\{BB_EMULATOR_SRC\}/(core/[\w/]+\.cpp)", cmake)]
    found += [os.path.join(yt, "server", m)
              for m in re.findall(r"\$\{BB_SERVER_SRC\}/(coop/[\w/]+\.cpp)", cmake)]
    found.append(os.path.join(gpu, "bbcoop", "revision.cmake"))
    return sorted(set(f for f in found if os.path.isfile(f)))


def closure(yt):
    gpu = os.path.join(yt, "bbport", "gpu")
    search = [os.path.join(gpu, "shim"), os.path.join(gpu, "shadps4"), gpu,
              os.path.join(yt, "emulator", "src"), os.path.join(yt, "server")]
    seen, stack = set(), sources(yt)
    while stack:
        path = os.path.normpath(stack.pop())
        if path in seen:
            continue
        seen.add(path)
        with open(path, encoding="utf-8", errors="replace") as f:
            text = f.read()
        for name in INCLUDE.findall(text):
            for base in [os.path.dirname(path)] + search:
                candidate = os.path.join(base, name)
                if os.path.isfile(candidate):
                    stack.append(candidate)
                    break
    extra = EXTRA + UI
    files = {os.path.relpath(p, yt) for p in seen if not os.path.relpath(p, yt).startswith(SKIP)}
    return sorted(files | {e for e in extra if os.path.isfile(os.path.join(yt, e))})


def git(yt, *args):
    return subprocess.run(["git", "-C", yt, *args], capture_output=True, text=True).stdout.strip()


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("checkout")
    ap.add_argument("--dry-run", action="store_true")
    args = ap.parse_args()
    yt = os.path.abspath(args.checkout)
    if not os.path.isfile(os.path.join(yt, "bbport", "gpu", "bbcoop.h")):
        sys.exit(f"{yt}: not a Yharnam Together checkout (no bbport/gpu/bbcoop.h)")
    files = closure(yt)
    old = set()
    record = os.path.join(VENDOR, "VENDOR.txt")
    if os.path.isfile(record):
        old = {l.strip() for l in open(record, encoding="utf-8") if l.startswith(("bbport/", "emulator/", "server/", "LICENSE"))}
    for f in sorted(old - set(files)):
        print("gone:", f)
    for f in sorted(set(files) - old):
        print("new: ", f)
    print(f"{len(files)} files")
    if args.dry_run:
        return
    if os.path.isdir(VENDOR):
        shutil.rmtree(VENDOR)
    for f in files:
        dest = os.path.join(VENDOR, f)
        os.makedirs(os.path.dirname(dest), exist_ok=True)
        shutil.copyfile(os.path.join(yt, f), dest)
    tag = git(yt, "describe", "--tags", "--exact-match") or git(yt, "describe", "--tags") or "?"
    with open(record, "w", encoding="utf-8") as out:
        out.write("Yharnam Together co-op sources, copied by tools/yt_vendor.py (docs/YT-COOP.md).\n")
        out.write(f"tag: {tag}\ncommit: {git(yt, 'rev-parse', 'HEAD') or '?'}\n")
        out.write(f"remote: {git(yt, 'remote', 'get-url', 'origin') or '?'}\n\n")
        out.write("\n".join(files) + "\n")


if __name__ == "__main__":
    main()
