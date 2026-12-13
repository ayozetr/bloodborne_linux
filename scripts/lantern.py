#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2026 bbport contributors
# SPDX-License-Identifier: GPL-2.0-or-later
"""The Hand Lantern stays lit through death (bbport.ini tweak_lantern_persists, #70), as a layer
for mods.py --ui-mods (run.sh): the game's event/common.emevd.dcx with two events of its own.

    lantern.py <game> --out <dir> [--config bbport.ini]

Prints the layer's folder, or an empty line when the switch is off or the game's file is not laid
out as expected (the game then keeps its own). A mod that replaces common.emevd.dcx is laid above
this layer and wins.

The lantern (EquipParamGoods 1412) lights by adding SpEffect 2010 ("lantern lit", endless, kept in
the save) and goes out with SpEffect 2010 ending under SpEffect 2011 ("lantern out"). Death clears
the character's effects, so the lantern was out after every death. The events:

- 70009871, started by event 0 on every map load and restarting itself: waits for SpEffect 2010
  and sets flag 70009870, then waits for SpEffect 2011 (the player put it out) and clears it.
  Death clears neither.
- 70009872, started by event 0 on every map load (after a death too): with flag 70009870 set it
  waits for the player to be alive and, if SpEffect 2010 is not on, adds it.

Flag 70009870 and the two event IDs (an event sets its own ID's flag when it ends) are in the
70009xxx block that event 0 already uses for its own flags (70009000-70009490); no event, talk
script, param or map of the game names them. The EMEVD (version 204, 64-bit, little-endian) is
rebuilt with the two events at the end of its event table, their instructions at the end of the
instruction table, their arguments at the end of the argument data and two RunEvent lines at the
end of event 0; every other byte is the game's, moved.
"""
import argparse
import hashlib
import os
import shutil
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from fromsoft_files import pack_dcx, unpack_dcx  # noqa: E402

KEY = 'tweak_lantern_persists'
PLAYER = 10000
LANTERN_LIT = 2010   # SpEffectParam "ランタン点灯"
LANTERN_OUT = 2011   # SpEffectParam "ランタン消灯"
FLAG = 70009870
WATCH_EVENT = 70009871
RELIGHT_EVENT = 70009872

HEADER = struct.Struct('<4sbbbbII' + 'QQ' * 8)   # 0x90 bytes
EVENT = struct.Struct('<QQqQqI4x')
INSTRUCTION = struct.Struct('<IIQqq')
ARG_REPLACEMENT_SIZE = 32
FIELDS = ('signature', 'big_endian', 'varint_check', 'unk1', 'unk2', 'version', 'file_size',
          'events_count', 'events_offset', 'instructions_count', 'instructions_offset',
          'unknown_count', 'unknown_offset', 'layers_count', 'layers_offset',
          'arg_replacements_count', 'arg_replacements_offset', 'linked_files_count',
          'linked_files_offset', 'base_args_size', 'base_args_offset', 'strings_size',
          'strings_offset')


def if_player_effect(condition, effect, state):
    """IfCharacterSpecialEffectState (4, 5): condition group, character, SpEffect, state."""
    return (4, 5, struct.pack('<b3xIIB3x', condition, PLAYER, effect, state))


def set_flag(flag, state):
    """SetEventFlag (2003, 2)."""
    return (2003, 2, struct.pack('<IB3x', flag, state))


def run_event(event_id):
    """RunEvent (2000, 0): slot 0, the event, no arguments (one zero)."""
    return (2000, 0, struct.pack('<IIi', 0, event_id, 0))


WATCH = [
    if_player_effect(0, LANTERN_LIT, 1),
    set_flag(FLAG, 1),
    if_player_effect(0, LANTERN_OUT, 1),
    set_flag(FLAG, 0),
    (1000, 4, struct.pack('<B3x', 1)),                                     # Restart
]
RELIGHT = [
    (1003, 1, struct.pack('<BBBxI', 4, 0, 0, FLAG)),                       # flag off: skip the rest
    (4, 0, struct.pack('<b3xIB3x', 0, PLAYER, 0)),                         # until the player is alive
    if_player_effect(1, LANTERN_LIT, 1),                                   # group 1: lit already
    (1000, 1, struct.pack('<BBbx', 1, 1, 1)),                              # group 1 true: skip one
    (2004, 8, struct.pack('<IIB3x', PLAYER, LANTERN_LIT, 0)),              # AddSpecialEffect
]


def read_header(data):
    header = dict(zip(FIELDS, HEADER.unpack_from(data, 0)))
    expected = {'signature': b'EVD\0', 'big_endian': 0, 'varint_check': -1, 'version': 204,
                'unknown_count': 0, 'layers_count': 0, 'linked_files_count': 0, 'strings_size': 0}
    for name, value in expected.items():
        if header[name] != value:
            raise ValueError(f'common.emevd: unexpected {name} {header[name]!r}')
    layout = [('events_offset', header['events_count'] * EVENT.size),
              ('instructions_offset', header['instructions_count'] * INSTRUCTION.size),
              ('base_args_offset', header['base_args_size']),
              ('arg_replacements_offset', header['arg_replacements_count'] * ARG_REPLACEMENT_SIZE)]
    at = HEADER.size
    for name, size in layout:
        if header[name] != at:
            raise ValueError(f'common.emevd: {name} is not where expected')
        at += size
    if not (header['unknown_offset'] == header['layers_offset'] == header['base_args_offset']
            and header['linked_files_offset'] == header['strings_offset'] == at == len(data)
            == header['file_size']):
        raise ValueError('common.emevd: sections are not laid out as expected')
    return header


def add_lantern_events(data):
    """The decompressed common.emevd with the two lantern events, run from event 0."""
    header = read_header(data)
    events = [list(EVENT.unpack_from(data, header['events_offset'] + i * EVENT.size))
              for i in range(header['events_count'])]
    instructions = [list(INSTRUCTION.unpack_from(data, header['instructions_offset']
                                                 + i * INSTRUCTION.size))
                    for i in range(header['instructions_count'])]
    base = bytearray(data[header['base_args_offset']:
                          header['base_args_offset'] + header['base_args_size']])
    replacements = data[header['arg_replacements_offset']:header['file_size']]
    ids = [event[0] for event in events]
    if ids[0] != 0 or events[0][2] != 0:
        raise ValueError('common.emevd: event 0 is not the first')
    if WATCH_EVENT in ids or RELIGHT_EVENT in ids:
        raise ValueError('common.emevd: the lantern events are there already')
    template_event = events[0]      # no argument replacements, the game's "none" offset
    no_layers = instructions[0][4]

    def instruction(category, index, args):
        nonlocal base
        base += b'\0' * (-len(base) % 4)
        offset = len(base)
        base += args
        return [category, index, len(args), offset, no_layers]

    # Two RunEvent lines at the end of event 0; the instructions of every later event move down.
    added = [instruction(*run_event(WATCH_EVENT)), instruction(*run_event(RELIGHT_EVENT))]
    end_of_zero = events[0][1]
    instructions[end_of_zero:end_of_zero] = added
    events[0][1] += len(added)
    for event in events[1:]:
        event[2] += len(added) * INSTRUCTION.size
    for event_id, lines in ((WATCH_EVENT, WATCH), (RELIGHT_EVENT, RELIGHT)):
        first = len(instructions)
        instructions += [instruction(*line) for line in lines]
        events.append([event_id, len(lines), first * INSTRUCTION.size,
                       0, template_event[4], 0])
    base += b'\0' * (-len(base) % 16)

    header['events_count'] = len(events)
    header['instructions_count'] = len(instructions)
    header['instructions_offset'] = header['events_offset'] + len(events) * EVENT.size
    header['base_args_offset'] = (header['instructions_offset']
                                  + len(instructions) * INSTRUCTION.size)
    header['unknown_offset'] = header['layers_offset'] = header['base_args_offset']
    header['base_args_size'] = len(base)
    header['arg_replacements_offset'] = header['base_args_offset'] + len(base)
    end = header['arg_replacements_offset'] + len(replacements)
    header['linked_files_offset'] = header['strings_offset'] = header['file_size'] = end
    out = bytearray(HEADER.pack(*(header[name] for name in FIELDS)))
    for event in events:
        out += EVENT.pack(*event)
    for line in instructions:
        out += INSTRUCTION.pack(*line)
    out += base + replacements
    if len(out) != end:
        raise ValueError('common.emevd: rebuilt file has the wrong size')
    return bytes(out)


def setting(config):
    """bbport.ini tweak_lantern_persists = 1."""
    try:
        lines = Path(config).read_text(encoding='utf-8').splitlines()
    except (OSError, TypeError, UnicodeDecodeError):
        return False
    for line in lines:
        key, _, value = line.partition('=')
        if key.strip() == KEY:
            return value.strip() == '1'
    return False


def game_file(game):
    """dvdroot_ps4/event/common.emevd.dcx, whatever the case of its folders and name."""
    folder = Path(game)
    for part in ('dvdroot_ps4', 'event', 'common.emevd.dcx'):
        match = [p for p in folder.iterdir() if p.name.casefold() == part] if folder.is_dir() else []
        if not match:
            raise FileNotFoundError('event/common.emevd.dcx not found in the game')
        folder = match[0]
    return folder


def layer(game, out):
    """<out>/lantern-<key>/dvdroot_ps4/event/common.emevd.dcx, made once per game file."""
    base = game_file(game)
    stat = base.stat()
    digest = hashlib.sha256(Path(__file__).read_bytes())
    digest.update(f'{base}\0{stat.st_size}\0{stat.st_mtime_ns}'.encode())
    folder = Path(out) / f'lantern-{digest.hexdigest()[:16]}'
    target = folder / 'dvdroot_ps4' / 'event' / base.name
    if not target.is_file():
        original = base.read_bytes()
        changed = pack_dcx(original, add_lantern_events(unpack_dcx(original)))
        target.parent.mkdir(parents=True, exist_ok=True)
        partial = target.with_name(target.name + '.part')
        partial.write_bytes(changed)
        os.replace(partial, target)
    for entry in Path(out).iterdir():
        if entry.name.startswith('lantern-') and entry != folder:
            shutil.rmtree(entry, ignore_errors=True)
    return folder


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('game', type=Path)
    parser.add_argument('--out', required=True, type=Path)
    parser.add_argument('--config', help='bbport.ini: tweak_lantern_persists')
    args = parser.parse_args(argv)
    if not setting(args.config):
        print('')
        return
    try:
        args.out.mkdir(parents=True, exist_ok=True)
        print(layer(args.game, args.out))
    except (OSError, ValueError, KeyError, struct.error) as error:
        print(f'Lantern through death: {error}; the game keeps its own events', file=sys.stderr)
        print('')


if __name__ == '__main__':
    main()
