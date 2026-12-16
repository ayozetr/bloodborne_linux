from paths import ROOT  # noqa: F401  (puts scripts/ on the path)
import contextlib
import io
import tempfile
import unittest
from pathlib import Path
from unittest import mock

import yt_coop_events

# Stands in for Yharnam Together's patcher: argv[1] the output folder, argv[2:] the game's event
# folders; copies each .emevd.dcx with a mark and writes a manifest, or fails on a file named bad.
FAKE_PATCHER = '''
import pathlib, sys
out = pathlib.Path(sys.argv[1])
for source in sys.argv[2:]:
    for path in pathlib.Path(source).glob('*.emevd.dcx'):
        if path.name.startswith('bad'):
            print('error: not 01.09', file=sys.stderr)
            sys.exit(1)
        out.mkdir(parents=True, exist_ok=True)
        (out / path.name).write_bytes(b'party:' + path.read_bytes())
(out / 'manifest.json').write_text('{}')
'''


class CoopEventsTests(unittest.TestCase):
    def setUp(self):
        self.tmp = Path(self.enterContext(tempfile.TemporaryDirectory()))
        patcher = self.tmp / 'party_boss_events.py'
        patcher.write_text(FAKE_PATCHER)
        self.enterContext(mock.patch.object(yt_coop_events, 'PATCHER', patcher))
        # A dump with the names in another case than the patcher's.
        self.events = self.tmp / 'game' / 'DVDROOT_PS4' / 'Event'
        self.events.mkdir(parents=True)
        (self.events / 'common.emevd.dcx').write_bytes(b'common')
        self.out = self.tmp / 'out'
        self.out.mkdir()

    def run_main(self, *args):
        printed, errors = io.StringIO(), io.StringIO()
        with contextlib.redirect_stdout(printed), contextlib.redirect_stderr(errors):
            yt_coop_events.main([str(self.tmp / 'game'), '--out', str(self.out), *args])
        return printed.getvalue().strip(), errors.getvalue()

    def test_off_gives_no_layer(self):
        self.assertEqual(self.run_main('--on', '0'), ('', ''))

    def test_made_once_and_laid_as_dvdroot_ps4(self):
        layer, _ = self.run_main('--on', '1')
        made = Path(layer) / 'dvdroot_ps4' / 'event' / 'common.emevd.dcx'
        self.assertEqual(made.read_bytes(), b'party:common')
        made.write_bytes(b'kept')
        self.assertEqual(self.run_main('--on', '1')[0], layer)
        self.assertEqual(made.read_bytes(), b'kept')

    def test_a_changed_game_file_makes_them_again_and_drops_the_old(self):
        first, _ = self.run_main('--on', '1')
        (self.events / 'm21_00_00_00.emevd.dcx').write_bytes(b'dream')
        second, _ = self.run_main('--on', '1')
        self.assertNotEqual(first, second)
        self.assertFalse(Path(first).exists())
        self.assertTrue((Path(second) / 'dvdroot_ps4' / 'event' / 'm21_00_00_00.emevd.dcx').is_file())

    def test_refused_files_leave_the_games_own(self):
        (self.events / 'bad.emevd.dcx').write_bytes(b'x')
        layer, errors = self.run_main('--on', '1')
        self.assertEqual(layer, '')
        self.assertIn('not 01.09', errors)
        self.assertEqual([p.name for p in self.out.iterdir()], [])

    def test_no_event_folder_leaves_the_games_own(self):
        empty = self.tmp / 'empty'
        empty.mkdir()
        printed = io.StringIO()
        with contextlib.redirect_stdout(printed), contextlib.redirect_stderr(io.StringIO()):
            yt_coop_events.main([str(empty), '--out', str(self.out), '--on', '1'])
        self.assertEqual(printed.getvalue().strip(), '')


class VendoredPatcherTests(unittest.TestCase):
    def test_the_vendored_patcher_is_there(self):
        self.assertTrue(yt_coop_events.PATCHER.is_file())


if __name__ == '__main__':
    unittest.main()
