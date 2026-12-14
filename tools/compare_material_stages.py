#!/usr/bin/env python3
# Copyright 2025-2026 João Vítor Silva
# SPDX-License-Identifier: Apache-2.0

"""Compares the materials of two flattened stages structurally, up to the names
of the shader nodes.

For every Material that both stages have, each node under it is reduced to a
signature: its shader id, its input values (type, value, colour space tag) and,
for a connected input, the signature of the node it reads. Two materials match
when they have the same set of signatures and the same surface root; prim names
and the connection paths that point at them play no part. Nodes with the same
signature are one node in the comparison, so a texture that one stage authors
twice and the other once is reported separately ("merged") rather than as a
difference of values.

Everything outside the materials (geometry, lights, cameras, bindings, layer
metadata) is compared property by property.

Usage:
  compare_material_stages.py compare OLD NEW   two .usda files, or two folders
                                               (files are paired by relative path)
  compare_material_stages.py dump SOURCE OUT   opens SOURCE (any format whose
                                               plugin is on PXR_PLUGINPATH_NAME)
                                               and writes the flattened stage to OUT
  compare_material_stages.py names FILE        checks the node names of FILE
                                               against the naming rule

Needs OpenUSD's Python modules (PYTHONPATH). Exit code 0 when every pair is the
same, or differs only in names (and merged duplicates, when --allow-merge is
given); 1 otherwise.
"""

import argparse
import hashlib
import os
import re
import sys

from pxr import Sdf, Usd, UsdShade

SURFACE_NAME = "Surface"
NODE_NAME = re.compile(r"^[a-z][a-z0-9]*(_[a-z0-9]+)*$")


def value_text(value):
    """A comparable text of an attribute value (floats print with full precision)."""
    if value is None:
        return "None"
    if isinstance(value, Sdf.AssetPath):
        return "asset(%s)" % value.path
    try:
        count = len(value)
    except TypeError:
        count = -1
    if count > 64:
        # A large array: compare a digest of its bytes.
        try:
            return "array(%d,%s)" % (count, hashlib.sha1(memoryview(value).tobytes()).hexdigest())
        except TypeError:
            return "array(%d,%s)" % (count, hashlib.sha1(str(value).encode()).hexdigest())
    if count >= 0 and not isinstance(value, str):
        return "(" + ",".join(value_text(v) for v in value) + ")"
    if isinstance(value, float):
        return repr(value)
    return str(value)


class Material:
    def __init__(self, prim):
        self.prim = prim
        self.nodes = {}  # name -> prim
        for child in prim.GetChildren():
            if child.IsA(UsdShade.Shader):
                self.nodes[child.GetName()] = child
        self._sig = {}

    def surface_root(self):
        out = UsdShade.Material(self.prim).GetSurfaceOutput("mtlx")
        if not out:
            return None
        for path in out.GetAttr().GetConnections():
            return path.GetPrimPath().name
        return None

    def signature(self, name, stack=()):
        if name in self._sig:
            return self._sig[name]
        if name in stack:
            raise RuntimeError("cycle at " + name)
        prim = self.nodes.get(name)
        if prim is None:
            return ("missing", name)
        shader = UsdShade.Shader(prim)
        sid = shader.GetIdAttr().Get()
        inputs = []
        for inp in shader.GetInputs():
            attr = inp.GetAttr()
            conns = attr.GetConnections()
            tag = attr.GetColorSpace() or ""
            if conns:
                parts = []
                for c in conns:
                    parts.append((self.signature(c.GetPrimPath().name, stack + (name,)),
                                  c.name))
                inputs.append((inp.GetBaseName(), str(attr.GetTypeName()), "conn", tuple(parts)))
            else:
                inputs.append((inp.GetBaseName(), str(attr.GetTypeName()), "value",
                               value_text(attr.Get()), tag))
        outputs = tuple(sorted((o.GetBaseName(), str(o.GetTypeName()))
                               for o in shader.GetOutputs()))
        sig = (str(sid), tuple(sorted(inputs, key=repr)), outputs)
        self._sig[name] = sig
        return sig


def materials_of(stage):
    out = {}
    for prim in stage.Traverse():
        if prim.IsA(UsdShade.Material):
            out[str(prim.GetPath())] = Material(prim)
    return out


def inside_material(prim):
    p = prim.GetParent()
    while p and p.GetPath() != Sdf.Path.absoluteRootPath:
        if p.IsA(UsdShade.Material):
            return True
        p = p.GetParent()
    return False


def other_properties(stage):
    """path -> {property: text} for every prim outside the materials, and for the
    Material prims themselves without the surface connection."""
    out = {}
    for prim in stage.Traverse():
        if inside_material(prim):
            continue
        props = {"@type": prim.GetTypeName(), "@specifier": str(prim.GetSpecifier())}
        for key in sorted(prim.GetAllMetadata().keys()):
            props["@meta:" + key] = str(prim.GetMetadata(key))
        for attr in prim.GetAttributes():
            if prim.IsA(UsdShade.Material) and attr.GetName() == "outputs:mtlx:surface":
                continue
            conns = [str(c) for c in attr.GetConnections()]
            props[attr.GetName()] = "%s %s %s" % (attr.GetTypeName(), value_text(attr.Get()),
                                                  conns)
        for rel in prim.GetRelationships():
            props["rel:" + rel.GetName()] = str([str(t) for t in rel.GetTargets()])
        out[str(prim.GetPath())] = props
    return out


def compare_stages(old, new, label, allow_merge):
    """Returns (status, lines): status is one of same, renamed, merged, different."""
    lines = []
    status = "same"
    # Outside the materials.
    a, b = other_properties(old), other_properties(new)
    for path in sorted(set(a) | set(b)):
        if path not in a or path not in b:
            lines.append("  prim only in %s: %s" % ("old" if path in a else "new", path))
            status = "different"
            continue
        for key in sorted(set(a[path]) | set(b[path])):
            if a[path].get(key) != b[path].get(key):
                lines.append("  %s.%s: %r -> %r" % (path, key, a[path].get(key),
                                                    b[path].get(key)))
                status = "different"
    la = old.GetRootLayer().customLayerData
    lb = new.GetRootLayer().customLayerData
    if la != lb:
        lines.append("  customLayerData differs")
        status = "different"

    # Materials.
    ma, mb = materials_of(old), materials_of(new)
    renamed = merged_total = nodes_old = nodes_new = 0
    for path in sorted(set(ma) | set(mb)):
        if path not in ma or path not in mb:
            lines.append("  material only in %s: %s" % ("old" if path in ma else "new", path))
            status = "different"
            continue
        x, y = ma[path], mb[path]
        sx = {x.signature(n) for n in x.nodes}
        sy = {y.signature(n) for n in y.nodes}
        rx, ry = x.surface_root(), y.surface_root()
        root_x = x.signature(rx) if rx else None
        root_y = y.signature(ry) if ry else None
        nodes_old += len(x.nodes)
        nodes_new += len(y.nodes)
        if sx != sy or root_x != root_y:
            status = "different"
            lines.append("  material %s differs structurally" % path)
            for s in sorted(sx - sy, key=repr)[:3]:
                names = [n for n in x.nodes if x.signature(n) == s]
                lines.append("    only in old: %s %s" % (names, s[0]))
            for s in sorted(sy - sx, key=repr)[:3]:
                names = [n for n in y.nodes if y.signature(n) == s]
                lines.append("    only in new: %s %s" % (names, s[0]))
            if root_x != root_y:
                lines.append("    surface roots differ")
            continue
        if len(x.nodes) != len(y.nodes):
            merged_total += abs(len(x.nodes) - len(y.nodes))
            lines.append("  material %s: %d nodes -> %d nodes (identical nodes merged)" %
                         (path, len(x.nodes), len(y.nodes)))
            if status in ("same", "renamed"):
                status = "merged"
        elif sorted(x.nodes) != sorted(y.nodes):
            renamed += 1
            if status == "same":
                status = "renamed"
    if status == "merged" and not allow_merge:
        status = "different"
    summary = "%s: %s (%d materials, nodes %d -> %d, %d renamed)" % (
        label, status, len(set(ma) & set(mb)), nodes_old, nodes_new, renamed)
    return status, [summary] + lines


def check_names(stage):
    problems = []
    for path, m in materials_of(stage).items():
        root = m.surface_root()
        if root != SURFACE_NAME:
            problems.append("%s: the surface node is %r, not %r" % (path, root, SURFACE_NAME))
        seen = set()
        for name in m.nodes:
            if name in seen:
                problems.append("%s: duplicate name %s" % (path, name))
            seen.add(name)
            if name == SURFACE_NAME or re.match(r"^Surface(_(bg|fg))+$", name):
                continue
            if name == "TexCoord":
                continue
            if not NODE_NAME.match(name):
                problems.append("%s: %r is not lower snake case" % (path, name))
    return problems


def open_stage(path):
    stage = Usd.Stage.Open(path)
    if stage is None:
        raise RuntimeError("could not open " + path)
    return stage


def usda_files(folder):
    out = {}
    for root, _, files in os.walk(folder):
        for f in files:
            if f.endswith(".usda"):
                full = os.path.join(root, f)
                out[os.path.relpath(full, folder)] = full
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)
    c = sub.add_parser("compare")
    c.add_argument("old")
    c.add_argument("new")
    c.add_argument("--allow-merge", action="store_true",
                   help="accept materials where identical nodes were merged")
    d = sub.add_parser("dump")
    d.add_argument("source")
    d.add_argument("out")
    n = sub.add_parser("names")
    n.add_argument("files", nargs="+")
    args = ap.parse_args()

    if args.cmd == "dump":
        text = open_stage(args.source).ExportToString(addSourceFileComment=False)
        os.makedirs(os.path.dirname(os.path.abspath(args.out)), exist_ok=True)
        with open(args.out, "w", encoding="utf-8", newline="") as f:
            f.write(text)
        return 0

    if args.cmd == "names":
        bad = 0
        for f in args.files:
            problems = check_names(open_stage(f))
            print("%s: %s" % (f, "ok" if not problems else "%d problem(s)" % len(problems)))
            for p in problems:
                print("  " + p)
            bad += len(problems)
        return 1 if bad else 0

    if os.path.isdir(args.old) and os.path.isdir(args.new):
        old, new = usda_files(args.old), usda_files(args.new)
        pairs = [(k, old[k], new[k]) for k in sorted(set(old) & set(new))]
        for k in sorted(set(old) ^ set(new)):
            print("unpaired file: " + k)
    else:
        pairs = [(os.path.basename(args.new), args.old, args.new)]
    counts = {}
    for label, a, b in pairs:
        status, lines = compare_stages(open_stage(a), open_stage(b), label, args.allow_merge)
        counts[status] = counts.get(status, 0) + 1
        print("\n".join(lines))
    print("total: " + ", ".join("%d %s" % (v, k) for k, v in sorted(counts.items())))
    return 1 if counts.get("different") else 0


if __name__ == "__main__":
    sys.exit(main())
