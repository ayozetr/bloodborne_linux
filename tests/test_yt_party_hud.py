from paths import ROOT  # noqa: F401  (puts scripts/ on the path)
import contextlib
import io
import tempfile
import unittest
from pathlib import Path

import mods


class PartyHudTests(unittest.TestCase):
    def test_the_vendored_patcher_and_its_icons_are_there(self):
        self.assertTrue((mods.YT_SCRIPTS / 'hud_patch.py').is_file())
        self.assertTrue((mods.YT_SCRIPTS / 'party_hud_icons.bin').is_file())

    def test_a_hud_it_cannot_patch_leaves_the_layers(self):
        with tempfile.TemporaryDirectory() as tmp:
            game = Path(tmp) / 'game'
            (game / 'dvdroot_ps4' / 'menu').mkdir(parents=True)
            (game / 'dvdroot_ps4' / 'menu' / 'fe.gfx').write_bytes(b'not a movie')
            (Path(tmp) / 'fov' / 'dvdroot_ps4' / 'param').mkdir(parents=True)
            layers = [('fov', Path(tmp) / 'fov')]
            errors = io.StringIO()
            with contextlib.redirect_stderr(errors):
                self.assertEqual(mods.with_party_hud(game, layers, Path(tmp) / 'out'), layers)
            self.assertIn('party HUD is off', errors.getvalue())

    def test_a_layer_it_cannot_read_leaves_the_layers(self):
        with tempfile.TemporaryDirectory() as tmp:
            layers = [('broken', Path(tmp) / 'nothing here')]
            with contextlib.redirect_stderr(io.StringIO()):
                self.assertEqual(mods.with_party_hud(Path(tmp), layers, Path(tmp) / 'out'), layers)


if __name__ == '__main__':
    unittest.main()
