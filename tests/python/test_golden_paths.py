# Copyright 2025-2026 João Vítor Silva
# SPDX-License-Identifier: Apache-2.0

"""Golden files carry no absolute paths (usd_scene_import_test.absolute_paths):
the detection itself, and the core's own .usda files."""

import os
import unittest

import usd_scene_import_test as t


class AbsolutePathsTest(unittest.TestCase):
    def test_absolute_asset_paths_are_found(self):
        for value in ("@/data/textures/a.png@", "@C:/data/a.png@", "@C:\\data\\a.png@",
                      "@\\\\host\\share\\a.png@"):
            self.assertTrue(t.absolute_paths("asset inputs:file = %s\n" % value), value)

    def test_placeholders_and_relative_paths_pass(self):
        text = ("asset inputs:file = @<DATA>/textures/a.png@\n"
                "asset inputs:file = @textures/a.png@\n"
                "asset inputs:file = @./a.png@\n"
                "string info = \"1/2\"\n")
        self.assertEqual(t.absolute_paths(text), [])

    def test_the_home_folder_is_found(self):
        home = os.path.expanduser("~")
        if len(home) <= 1:
            self.skipTest("no home folder")
        self.assertTrue(t.absolute_paths('string doc = "%s/scene"\n' % home.replace("\\", "/")))

    def test_core_usda_files_are_portable(self):
        folder = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "data")
        self.assertEqual(t.goldens_with_absolute_paths(folder), {})


if __name__ == "__main__":
    unittest.main()
