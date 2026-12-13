# SPDX-FileCopyrightText: Copyright 2026 bbport contributors
# SPDX-License-Identifier: GPL-2.0-or-later
from paths import ROOT
import struct
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

import fromsoft_files
import lantern

NONE = 0xFFFFFFFF  # the game's "no table" offset: a 32-bit -1 in a 64-bit field


def emevd(events, replacements=b''):
    """A common.emevd laid out as the game's (version 204, 64-bit): events [(id, [(category,
    index, args)], replacement count, replacement offset, rest)], then the argument replacements."""
    instructions, base, table = [], bytearray(), bytearray()
    for event_id, lines, count, offset, rest in events:
        table += lantern.EVENT.pack(event_id, len(lines), len(instructions) * 32, count, offset, rest)
        for category, index, args in lines:
            instructions.append(lantern.INSTRUCTION.pack(category, index, len(args), len(base), NONE))
            base += args
    base += b'\0' * (-len(base) % 16)
    header = dict.fromkeys(lantern.FIELDS, 0)
    header.update(signature=b'EVD\0', varint_check=-1, version=204, events_count=len(events),
                  events_offset=lantern.HEADER.size, instructions_count=len(instructions))
    header['instructions_offset'] = lantern.HEADER.size + len(table)
    header['base_args_offset'] = header['instructions_offset'] + 32 * len(instructions)
    header['unknown_offset'] = header['layers_offset'] = header['base_args_offset']
    header['base_args_size'] = len(base)
    header['arg_replacements_count'] = len(replacements) // 32
    header['arg_replacements_offset'] = header['base_args_offset'] + len(base)
    end = header['arg_replacements_offset'] + len(replacements)
    header['linked_files_offset'] = header['strings_offset'] = header['file_size'] = end
    return (lantern.HEADER.pack(*(header[f] for f in lantern.FIELDS)) + bytes(table)
            + b''.join(instructions) + bytes(base) + replacements)


GAME = emevd([
    (0, [(2003, 2, struct.pack('<IB3x', 70009200, 1)), (2000, 0, struct.pack('<IIi', 0, 9000, 0))],
     0, NONE, 0),
    (50, [(1001, 0, struct.pack('<f', 1.0))], 0, NONE, 0),
    (9000, [(4, 0, struct.pack('<b3xIB3x', 0, 10000, 1)), (1000, 4, struct.pack('<B3x', 0))],
     1, 0, 1),
], replacements=struct.pack('<QQQii', 1, 4, 0, 4, 0))


def parse(data):
    """{event id: (event fields, [(category, index, args, layers)])} and the replacements."""
    header = lantern.read_header(data)
    events = {}
    for i in range(header['events_count']):
        event = lantern.EVENT.unpack_from(data, header['events_offset'] + i * 48)
        lines = []
        for k in range(event[1]):
            category, index, size, offset, layers = lantern.INSTRUCTION.unpack_from(
                data, header['instructions_offset'] + event[2] + 32 * k)
            at = header['base_args_offset'] + offset
            lines.append((category, index, data[at:at + size], layers))
        events[event[0]] = (event, lines)
    return events, data[header['arg_replacements_offset']:]


def dcx(body):
    header = bytearray(0x4C)
    header[0:4] = b'DCX\0'
    header[0x28:0x2C] = b'DFLT'
    return fromsoft_files.pack_dcx(bytes(header), body)


class LanternTests(unittest.TestCase):
    def test_events_are_added_and_the_game_s_kept(self):
        before, replacements = parse(GAME)
        after, replacements_after = parse(lantern.add_lantern_events(GAME))
        self.assertEqual(replacements_after, replacements)
        for event_id in (50, 9000):
            self.assertEqual(after[event_id][1], before[event_id][1])
            self.assertEqual(after[event_id][0][3:], before[event_id][0][3:])
        zero = after[0][1]
        self.assertEqual(zero[:2], before[0][1])
        self.assertEqual([(c, i, struct.unpack('<IIi', a)) for c, i, a, _ in zero[2:]],
                         [(2000, 0, (0, lantern.WATCH_EVENT, 0)), (2000, 0, (0, lantern.RELIGHT_EVENT, 0))])
        for event_id, lines in ((lantern.WATCH_EVENT, lantern.WATCH),
                                (lantern.RELIGHT_EVENT, lantern.RELIGHT)):
            event, got = after[event_id]
            self.assertEqual([(c, i, a) for c, i, a, _ in got], lines)
            self.assertTrue(all(layers == NONE for *_, layers in got))
            self.assertEqual(event[3:], (0, NONE, 0))

    def test_watch_and_relight_say_what_they_mean(self):
        self.assertEqual(lantern.WATCH[0], (4, 5, struct.pack('<iIII', 0, 10000, 2010, 1)))
        self.assertEqual(lantern.WATCH[2], (4, 5, struct.pack('<iIII', 0, 10000, 2011, 1)))
        self.assertEqual(lantern.RELIGHT[0], (1003, 1, bytes([4, 0, 0, 0]) + struct.pack('<I', 70009870)))
        self.assertEqual(len(lantern.RELIGHT) - 1, lantern.RELIGHT[0][2][0])  # skips all the rest
        self.assertEqual(lantern.RELIGHT[-1], (2004, 8, struct.pack('<III', 10000, 2010, 0)))

    def test_twice_or_another_layout_is_refused(self):
        with self.assertRaises(ValueError):
            lantern.add_lantern_events(lantern.add_lantern_events(GAME))
        moved = bytearray(GAME)
        struct.pack_into('<I', moved, 8, 205)  # another version
        with self.assertRaises(ValueError):
            lantern.add_lantern_events(bytes(moved))

    def test_layer_only_with_the_setting(self):
        with tempfile.TemporaryDirectory() as tmp:
            game, out, ini = Path(tmp) / 'game', Path(tmp) / 'out', Path(tmp) / 'bbport.ini'
            (game / 'dvdroot_ps4' / 'event').mkdir(parents=True)
            (game / 'dvdroot_ps4' / 'event' / 'common.emevd.dcx').write_bytes(dcx(GAME))

            def run():
                return subprocess.run([sys.executable, str(ROOT / 'scripts/lantern.py'), str(game),
                                       '--out', str(out), '--config', str(ini)],
                                      capture_output=True, text=True, check=True).stdout.strip()

            ini.write_text('[bbport]\ntweak_lantern_persists=0\n')
            self.assertEqual(run(), '')
            ini.write_text('[bbport]\ntweak_lantern_persists = 1\n')
            folder = Path(run())
            made = folder / 'dvdroot_ps4' / 'event' / 'common.emevd.dcx'
            self.assertIn(lantern.WATCH_EVENT, parse(fromsoft_files.unpack_dcx(made.read_bytes()))[0])
            self.assertEqual(Path(run()), folder)

    def test_a_broken_game_file_leaves_no_layer(self):
        with tempfile.TemporaryDirectory() as tmp:
            game, out, ini = Path(tmp) / 'game', Path(tmp) / 'out', Path(tmp) / 'bbport.ini'
            (game / 'dvdroot_ps4' / 'event').mkdir(parents=True)
            (game / 'dvdroot_ps4' / 'event' / 'common.emevd.dcx').write_bytes(dcx(b'EVD\0broken'))
            ini.write_text('tweak_lantern_persists=1\n')
            result = subprocess.run([sys.executable, str(ROOT / 'scripts/lantern.py'), str(game),
                                     '--out', str(out), '--config', str(ini)],
                                    capture_output=True, text=True, check=True)
            self.assertEqual(result.stdout.strip(), '')
            self.assertIn('the game keeps its own events', result.stderr)


if __name__ == '__main__':
    unittest.main()
