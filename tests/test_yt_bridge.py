# SPDX-FileCopyrightText: Copyright 2026 bbport contributors
# SPDX-License-Identifier: GPL-2.0-or-later
"""The GPU library's bridge to Yharnam Together's co-op API is the one bbcoop.h asks for."""
from paths import ROOT
import subprocess
import sys
import unittest


class YtBridgeTests(unittest.TestCase):
    def test_bridge_is_up_to_date(self):
        run = subprocess.run([sys.executable, str(ROOT / 'tools' / 'yt_bridge.py'), '--check'],
                             capture_output=True, text=True)
        self.assertEqual(run.returncode, 0, run.stdout + run.stderr)


if __name__ == '__main__':
    unittest.main()
