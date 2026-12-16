#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2026 bbport contributors
# SPDX-License-Identifier: GPL-2.0-or-later
"""Yharnam Together's co-op map event files, a layer under the mods (docs/YT-COOP.md).

    python3 scripts/yt_coop_events.py <game> --out <folder> --on 0|1

Yharnam Together's co-op plays with copies of the game's map event files changed for a party:
a guest finishes boss events (their loot, trophies and progress), runs the death and Hunter's
Dream events, sees and enters boss fogs, picks up its own copy of some items, and so on (its
tools/re/party_boss_events.py, vendored in gpu/bbnetyt/vendor, says what each change is). Its
launcher makes them from the player's own game; this does the same, once per game and patcher:
<out>/events-<key>/dvdroot_ps4/event, printed for run.sh to lay under the player's mods. Prints
nothing (the game's own files) when off or when the patcher refuses the files (another release
of the game: it needs 01.09).
"""
import argparse
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parent.parent
PATCHER = ROOT / 'gpu' / 'bbnetyt' / 'vendor' / 'tools' / 're' / 'party_boss_events.py'
PREFIX = 'events-'


def event_folder(game):
    """The game's dvdroot_ps4/event, whatever the case of its names."""
    folder = Path(game)
    for part in ('dvdroot_ps4', 'event'):
        match = [p for p in folder.iterdir() if p.name.casefold() == part] if folder.is_dir() else []
        if not match:
            raise FileNotFoundError(f'no {part} in {folder}')
        folder = match[0]
    return folder


def key_of(events):
    """What the files are made from: the patcher and each event file (name, size, time)."""
    digest = hashlib.sha256(PATCHER.read_bytes())
    for path in sorted(events.iterdir()):
        if path.name.casefold().endswith('.emevd.dcx'):
            stat = path.stat()
            digest.update(f'{path.name}\0{stat.st_size}\0{stat.st_mtime_ns}\0'.encode())
    return digest.hexdigest()[:16]


def layer(game, out, python=sys.executable):
    events = event_folder(game)
    folder = Path(out) / f'{PREFIX}{key_of(events)}'
    target = folder / 'dvdroot_ps4' / 'event'
    if not (target / 'manifest.json').is_file():
        # Made beside the result and moved in whole: a run cut short leaves nothing half made.
        with tempfile.TemporaryDirectory(dir=out) as tmp:
            made = Path(tmp) / 'event'
            run = subprocess.run([python, '-I', str(PATCHER), str(made), str(events)],
                                 capture_output=True, text=True)
            if run.returncode != 0 or not (made / 'manifest.json').is_file():
                lines = (run.stderr or run.stdout).strip().splitlines()
                raise ValueError(lines[-1] if lines else 'the patcher failed')
            # Its manifest.json goes with them, as Yharnam Together's launcher copies it.
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.move(str(made), str(target))
    # Older results (another game folder, another patcher) are dropped.
    for entry in Path(out).iterdir():
        if entry.name.startswith(PREFIX) and entry != folder:
            shutil.rmtree(entry, ignore_errors=True)
    return folder


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('game', type=Path)
    parser.add_argument('--out', required=True, type=Path)
    parser.add_argument('--on', choices=('0', '1'), default='0')
    args = parser.parse_args(argv)
    if args.on != '1':
        print('')
        return
    try:
        args.out.mkdir(parents=True, exist_ok=True)
        print(layer(args.game, args.out))
    except (OSError, ValueError) as error:
        print(f'Co-op event files: {error}; the game keeps its own', file=sys.stderr)
        print('')


if __name__ == '__main__':
    main()
