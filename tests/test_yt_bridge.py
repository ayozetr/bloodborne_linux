# SPDX-FileCopyrightText: Copyright 2026 bbport contributors
# SPDX-License-Identifier: GPL-2.0-or-later
"""What tools/yt_bridge.py and tools/yt_ui.py write from the vendored Yharnam Together is up to date."""
from paths import ROOT
import subprocess
import sys
import unittest


class YtBridgeTests(unittest.TestCase):
    def test_bridge_is_up_to_date(self):
        run = subprocess.run([sys.executable, str(ROOT / 'tools' / 'yt_bridge.py'), '--check'],
                             capture_output=True, text=True)
        self.assertEqual(run.returncode, 0, run.stdout + run.stderr)

    def test_screens_are_up_to_date(self):
        run = subprocess.run([sys.executable, str(ROOT / 'tools' / 'yt_ui.py'), '--check'],
                             capture_output=True, text=True)
        self.assertEqual(run.returncode, 0, run.stdout + run.stderr)


if __name__ == '__main__':
    unittest.main()
