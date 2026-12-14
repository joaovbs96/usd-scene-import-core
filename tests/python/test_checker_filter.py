# Copyright 2025-2026 João Vítor Silva
# SPDX-License-Identifier: Apache-2.0

"""The usdchecker filter for an OpenUSD built without MaterialX
(usd_scene_import_test.filter_usdchecker). The text is what such a build
prints, where the Sdr registry does not know the MaterialX nodes; the filter
is tested with that flag set by hand so it also runs where the registry
knows them."""

import unittest

import usd_scene_import_test as t

MISSING = ("Error: (usdShadeValidators:ShaderSdrCompliance.MissingShaderIdInRegistry) "
           "shaderId '%s' specified on shader prim </Scene/Materials/%s> not found in "
           "sdrRegistry.")
NO_MATERIALX_OUT = "\n".join(
    ["Validation Result with no explicit variants set",
     MISSING % ("ND_open_pbr_surface_surfaceshader", "Default/OpenPbrSurface"),
     MISSING % ("ND_image_color3", "Painted/BaseColorImage"),
     MISSING % ("ND_geompropvalue_vector2", "Painted/TexCoord"),
     "Failed!"]) + "\n"


class CheckerFilterTest(unittest.TestCase):
    def test_materialx_ids_only_pass(self):
        code, out, err = t.filter_usdchecker(1, NO_MATERIALX_OUT, "", False)
        self.assertEqual(code, 0, out + err)
        self.assertIn("Success", out + err)

    def test_extra_error_still_fails(self):
        extra = NO_MATERIALX_OUT + "Error: (usdGeomValidators:SomeRule) prim </a> is broken.\n"
        self.assertEqual(t.filter_usdchecker(1, extra, "", False)[0], 1)

    def test_non_materialx_missing_id_fails(self):
        text = NO_MATERIALX_OUT + MISSING % ("UsdPreviewSurface", "x/y") + "\n"
        self.assertEqual(t.filter_usdchecker(1, text, "", False)[0], 1)

    def test_warning_still_fails(self):
        text = NO_MATERIALX_OUT + "Warning: (someRule) something.\n"
        self.assertEqual(t.filter_usdchecker(1, text, "", False)[0], 1)

    def test_plugin_warnings_on_stderr_do_not_count(self):
        err = ("Warning: in ReadText at line 224 of /src/fileFormat.cpp -- "
               "scene.xml: line 23: unsupported element; dropped\n")
        code, out, err2 = t.filter_usdchecker(1, NO_MATERIALX_OUT, err, False)
        self.assertEqual(code, 0, out + err2)
        # An error of the same kind is not a warning about the file: it still fails.
        bad = err + "Error: in ReadText at line 1 of /src/x.cpp -- broken\n"
        self.assertEqual(t.filter_usdchecker(1, NO_MATERIALX_OUT, bad, False)[0], 1)

    def test_registry_knows_nodes_unchanged(self):
        self.assertEqual(t.filter_usdchecker(1, NO_MATERIALX_OUT, "", True),
                         (1, NO_MATERIALX_OUT, ""))

    def test_success_unchanged(self):
        self.assertEqual(t.filter_usdchecker(0, "Success!\n", "", False),
                         (0, "Success!\n", ""))


if __name__ == "__main__":
    unittest.main()
