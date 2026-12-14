# Copyright 2025-2026 João Vítor Silva
# SPDX-License-Identifier: Apache-2.0

"""usdchecker on the file the authoring unit test writes (the data folder of
this test is that test's output folder)."""

import unittest

import usd_scene_import_test as t


class AuthoredFileCheckerTest(unittest.TestCase):
    def test_usdchecker_passes(self):
        code, out, err = t.run_usdchecker(t.data("authoring.usda"))
        self.assertEqual(code, 0, out + err)


if __name__ == "__main__":
    unittest.main()
