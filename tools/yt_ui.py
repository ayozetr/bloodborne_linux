#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2026 bbport contributors
# SPDX-License-Identifier: GPL-2.0-or-later
"""Take Yharnam Together's co-op screens out of its overlay (docs/YT-COOP.md).

    python3 tools/yt_ui.py           # write gpu/shim/yt/yt_overlay_parts.inc
    python3 tools/yt_ui.py --check   # 0 when it is up to date (tests/test_yt_bridge.py)

Yharnam Together draws its co-op screens (the team screen, the team loading screen, the party
list, the compass, the pings, the map, the travel question, the cutscene vote, invasions) in its
one overlay file, bbport/gpu/shim/bbport_overlay.cpp, beside its own settings menu. The parts
this port draws are taken out of the vendored copy by their namespaces, unchanged, and
gpu/shim/bbport_yt_overlay.cpp includes them with what they need around them. Changes this port
must make inside them are in gpu/shim/yt/yt_overlay.patch, applied after the cut. Run this after
every tools/yt_vendor.py; a patch that no longer applies says which part changed.

The map screen's area pictures and names (Yharnam Together's bbport_map_art, bbport_map_collision
and bbport_map_charts) are copied beside them as gpu/shim/yt/yt_map_*, with the few changes this
port needs (MAP_FILES below): its namespace BbMapArt is BbYtMapArt here, since the Hunter's Atlas
has its own BbMapArt, and its includes point at the vendored files.
"""
import os
import re
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SOURCE = os.path.join(ROOT, "gpu", "bbnetyt", "vendor", "bbport", "gpu", "shim", "bbport_overlay.cpp")
OUT_DIR = os.path.join(ROOT, "gpu", "shim", "yt")
OUT = os.path.join(OUT_DIR, "yt_overlay_parts.inc")
SHIM = os.path.dirname(SOURCE)
VENDORED = "bbnetyt/vendor/bbport/gpu/shim/"
# Each map file: its copy's name, and the exact changes made to it (each must be found once).
INCLUDES = [('#include "bbport_map_art.h"', '#include "yt_map_art.h"'),
            ('#include "bbport_map_charts.h"', '#include "yt_map_charts.h"'),
            ('#include "bbport_game_art.h"', f'#include "{VENDORED}bbport_game_art.h"'),
            ('#include "bbport_save_editor.h"', f'#include "{VENDORED}bbport_save_editor.h"'),
            ('#include "../bbcoop.h"', '#include "bbnetyt/vendor/bbport/gpu/bbcoop.h"')]
MAP_FILES = {
    "bbport_map_art.h": ("yt_map_art.h", []),
    "bbport_map_art.cpp": ("yt_map_art.cpp", []),
    "bbport_map_collision.cpp": ("yt_map_collision.cpp", []),
    "bbport_map_charts.h": ("yt_map_charts.h", []),
    # The charts name lamps and areas in the menus' language: this port's, by its code.
    # The game's files are found whatever the case of their folders' names (a dump may have
    # map/mapstudio for map/MapStudio): its Linux fork does it only when it prepares the maps.
    "bbport_map_charts.cpp": ("yt_map_charts.cpp", [
        ('#include "bbport_settings.h"', '#include "../bbport_yt_overlay.h"'),
        ("namespace BbMapCharts {\n",
         "namespace BbMapCharts {\n\n"
         "// bbport: the game's files whatever the case of their names (tools/yt_ui.py).\n"
         "static std::filesystem::path ResolveIgnoringCase(const std::filesystem::path& root, "
         "const std::string& relative);\n"),
        ("return ReadFile(std::filesystem::u8path(path));",
         'return ReadFile(ResolveIgnoringCase({}, path));'),
        ("std::ifstream file(std::filesystem::u8path(path), std::ios::binary);",
         'std::ifstream file(ResolveIgnoringCase({}, path), std::ios::binary);'),
        ("BbSettings::LanguageCode(BbSettings::Get().menu_language.load())",
         "BbYtOverlay::MenuLanguageCode()")]),
}
PATCH = os.path.join(OUT_DIR, "yt_overlay.patch")


def find(lines, pattern, start=0):
    rx = re.compile(pattern)
    for i in range(start, len(lines)):
        if rx.search(lines[i]):
            return i
    raise SystemExit(f"yt_ui.py: {pattern!r} not found in the overlay (after line {start + 1})")


def with_comment(lines, i):
    """Line i, and the comment block right above it."""
    while i > 0 and lines[i - 1].startswith("//"):
        i -= 1
    return i


def cut(lines):
    parts = []
    # The co-op art and the game's menu art, and the party list's HP bar declarations.
    a = with_comment(lines, find(lines, r"^namespace CoopArt \{"))
    b = find(lines, r"^\} // namespace Party$", a) + 1
    parts.append(("the co-op art, the game's menu art", a, b))
    # The settings menu's look (colours, key guide, ornaments), up to its own state: the menu's
    # tabs after it are this port's own menu's business.
    a = with_comment(lines, find(lines, r"^namespace Ui \{"))
    b = find(lines, r"^struct State \{", a)
    parts.append(("the menus' look (Ui), without the settings menu", a, b))
    # The co-op screens from the team screen to invasions, the map and the team's travel question.
    a = with_comment(lines, find(lines, r"^namespace Team \{"))
    b = find(lines, r"^\} // namespace TeamTravel$", a) + 1
    parts.append(("the co-op screens, the map, the team's travel question", a, b))
    out = ["// GENERATED by tools/yt_ui.py from gpu/bbnetyt/vendor/bbport/gpu/shim/bbport_overlay.cpp",
           "// (Yharnam Together's overlay), then gpu/shim/yt/yt_overlay.patch: do not edit.", ""]
    for name, a, b in parts:
        out.append(f"// ---- {name}: its lines {a + 1}-{b} ----")
        # The map's art is BbYtMapArt in this port (MAP_FILES).
        out.extend(re.sub(r"\bBbMapArt\b", "BbYtMapArt", line) for line in lines[a:b])
        if name.startswith("the menus' look"):
            out.append("} // namespace Ui (cut here: tools/yt_ui.py)")
        out.append("")
    return "\n".join(out) + "\n"


def render():
    with open(SOURCE, encoding="utf-8") as f:
        text = cut(f.read().split("\n"))
    if os.path.isfile(PATCH) and os.path.getsize(PATCH):
        with tempfile.TemporaryDirectory() as tmp:
            path = os.path.join(tmp, "yt_overlay_parts.inc")
            with open(path, "w", encoding="utf-8", newline="\n") as f:
                f.write(text)
            run = subprocess.run(["patch", "--quiet", "--no-backup-if-mismatch", "-p0", path, PATCH],
                                 capture_output=True, text=True)
            if run.returncode:
                raise SystemExit("yt_ui.py: yt_overlay.patch does not apply:\n" + run.stdout + run.stderr)
            with open(path, encoding="utf-8") as f:
                text = f.read()
    return text


def map_file(name):
    copy, changes = MAP_FILES[name]
    with open(os.path.join(SHIM, name), encoding="utf-8", newline="") as f:
        text = f.read()
    for old, new in changes:
        if text.count(old) != 1:
            raise SystemExit(f"yt_ui.py: {old!r} is not once in {name}: see MAP_FILES")
        text = text.replace(old, new)
    for old, new in INCLUDES:
        text = text.replace(old, new)
    text = re.sub(r"\bBbMapArt\b", "BbYtMapArt", text)
    header = (f"// GENERATED by tools/yt_ui.py from gpu/bbnetyt/vendor/bbport/gpu/shim/{name}\n"
              "// (Yharnam Together's), renamed for this port: do not edit.\n")
    return copy, header + text


def outputs():
    yield "yt_overlay_parts.inc", render()
    for name in MAP_FILES:
        yield map_file(name)


def main():
    stale = []
    for name, text in outputs():
        path = os.path.join(OUT_DIR, name)
        if "--check" in sys.argv[1:]:
            current = open(path, encoding="utf-8", newline="").read() if os.path.isfile(path) else ""
            if current != text:
                stale.append(name)
            continue
        os.makedirs(OUT_DIR, exist_ok=True)
        with open(path, "w", encoding="utf-8", newline="") as f:
            f.write(text)
    if stale:
        print(f"gpu/shim/yt/{', '.join(stale)} out of date: python3 tools/yt_ui.py")
        sys.exit(1)


if __name__ == "__main__":
    main()
