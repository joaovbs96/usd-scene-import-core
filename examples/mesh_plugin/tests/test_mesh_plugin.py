# Copyright 2025-2026 João Vítor Silva
# SPDX-License-Identifier: Apache-2.0

"""Opens the example plugin's files the way a host does (CTest puts the plugin
on PXR_PLUGINPATH_NAME and the core's helpers on PYTHONPATH)."""

import os
import tempfile
import unittest

from pxr import Sdf, Tf, UsdGeom, UsdShade

import usd_scene_import_test as t


class MeshPluginTest(unittest.TestCase):
    def test_mesh_and_material(self):
        stage = t.open_stage(t.data("quad.exmesh"))
        self.assertEqual(stage.GetDefaultPrim().GetPath(), Sdf.Path("/Scene"))
        self.assertEqual(UsdGeom.GetStageUpAxis(stage), UsdGeom.Tokens.y)
        mesh = UsdGeom.Mesh(stage.GetPrimAtPath("/Scene/Mesh"))
        self.assertTrue(mesh)
        self.assertEqual(list(mesh.GetFaceVertexCountsAttr().Get()), [4])
        self.assertEqual(len(mesh.GetPointsAttr().Get()), 4)
        material, _ = UsdShade.MaterialBindingAPI(mesh.GetPrim()).ComputeBoundMaterial()
        self.assertEqual(material.GetPath(), Sdf.Path("/Scene/Materials/Default"))
        source = material.GetSurfaceOutput("mtlx").GetConnectedSources()[0][0].source
        shader = UsdShade.Shader(source.GetPrim())
        self.assertEqual(shader.GetIdAttr().Get(), t.MATERIALX_NODE)

    def test_usdchecker(self):
        code, out, err = t.run_usdchecker(t.data("quad.exmesh"))
        self.assertEqual(code, 0, out + err)

    def test_unknown_invalid_values_is_refused(self):
        ok, err = t.open_in_subprocess(
            t.data("quad.exmesh") + ":SDF_FORMAT_ARGS:invalidValues=sometimes")
        self.assertFalse(ok)
        self.assertIn("invalidValues", err)

    def test_text_output(self):
        layer = Sdf.Layer.FindOrOpen(t.data("quad.exmesh"))
        self.assertIsNotNone(layer)
        self.assertIn("def Mesh", layer.ExportToString())

    def test_writing_is_refused(self):
        layer = Sdf.Layer.FindOrOpen(t.data("quad.exmesh"))
        with tempfile.TemporaryDirectory() as folder:
            # The plugin posts an error, which Python raises.
            with self.assertRaises(Tf.ErrorException):
                layer.Export(os.path.join(folder, "out.exmesh"))
            self.assertFalse(os.path.exists(os.path.join(folder, "out.exmesh")))


if __name__ == "__main__":
    unittest.main()
