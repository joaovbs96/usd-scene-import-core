# Copyright 2025-2026 João Vítor Silva
# SPDX-License-Identifier: Apache-2.0

"""Shared helpers for the plugin tests. CTest sets PXR_PLUGINPATH_NAME,
PYTHONPATH, PATH, USD_SCENE_IMPORT_USD_BIN and USD_SCENE_IMPORT_TEST_DATA (the
plugin tests use the OpenUSD the plugin was built against, not a pip package)."""

import contextlib
import os
import re
import subprocess
import sys
import unittest

from pxr import Usd

DATA = os.environ.get("USD_SCENE_IMPORT_TEST_DATA", "")
USD_BIN = os.environ.get("USD_SCENE_IMPORT_USD_BIN", "")


def data(*parts):
    return os.path.normpath(os.path.join(DATA, *parts))


def open_stage(path, **args):
    """Opens a file with Usd.Stage.Open, optionally with format arguments."""
    if args:
        # Sdf separates format arguments with '&'.
        path += ":SDF_FORMAT_ARGS:" + "&".join("%s=%s" % kv for kv in args.items())
    stage = Usd.Stage.Open(path)
    if stage is None:
        raise RuntimeError("could not open " + path)
    return stage


@contextlib.contextmanager
def environment(**values):
    """Sets environment variables for this process and restores them after."""
    old = {k: os.environ.get(k) for k in values}
    os.environ.update(values)
    try:
        yield
    finally:
        for k, v in old.items():
            if v is None:
                os.environ.pop(k, None)
            else:
                os.environ[k] = v


def run_tool(tool, *args, env_extra=None):
    """Runs an OpenUSD command-line tool (usdcat, usdchecker) and returns
    (exit code, stdout, stderr). The plugin's warnings land on stderr: they are
    not failures, so tests judge the exit code and stdout."""
    exe = os.path.join(USD_BIN, tool + (".exe" if os.name == "nt" else ""))
    env = dict(os.environ)
    env.update(env_extra or {})
    p = subprocess.run([exe] + list(args), capture_output=True, text=True, env=env)
    return p.returncode, p.stdout, p.stderr


MATERIALX_NODE = "ND_open_pbr_surface_surfaceshader"


def materialx_registered():
    """True when the Sdr registry of this OpenUSD knows the MaterialX nodes
    (an OpenUSD built with MaterialX)."""
    from pxr import Sdr
    return Sdr.Registry().GetShaderNodeByIdentifier(MATERIALX_NODE) is not None


def filter_usdchecker(code, out, err, materialx_known):
    """The result of usdchecker, for an OpenUSD with or without MaterialX.

    With the MaterialX nodes registered the result is returned as it is. An
    OpenUSD built without MaterialX reports every MaterialX shader a plugin
    writes as "MissingShaderIdInRegistry" (shaderId 'ND_...'). Then those
    lines are the only errors accepted: if every Error/Warning line is one of
    them the exit code becomes 0; any other Error or Warning line keeps the
    failure. Warnings a plugin posts about its source file ("Warning: in
    <function> at line ..." on stderr) are not results of the check and do not
    count, as they do not where usdchecker succeeds. Returns (code, out, err).

    The plugins need MaterialX to build; this only lets their tests run on an
    OpenUSD without it."""
    if materialx_known or code == 0:
        return code, out, err
    accepted = ("usdShadeValidators:ShaderSdrCompliance.MissingShaderIdInRegistry) "
                "shaderId 'ND_")
    other = 0
    for line in out.splitlines() + err.splitlines():
        s = line.strip()
        if s.startswith("Warning: in "):
            continue
        if s.startswith(("Error:", "Warning:")):
            if not (s.startswith("Error: (") and accepted in s):
                other += 1
        elif s.startswith("Failed") and s != "Failed!":
            other += 1
    if other:
        return code, out, err
    note = ("Success (filtered: only MaterialX shader ids unknown to this OpenUSD's Sdr "
            "registry were reported)")
    return 0, out, err + "\n" + note + "\n"


def run_usdchecker(*args, env_extra=None):
    """usdchecker through run_tool, with filter_usdchecker applied for an
    OpenUSD without MaterialX. Use this in every test that runs usdchecker."""
    code, out, err = run_tool("usdchecker", *args, env_extra=env_extra)
    if code == 0:
        return code, out, err
    return filter_usdchecker(code, out, err, materialx_registered())


def open_in_subprocess(path, env_extra=None):
    """Opens a layer in a separate Python and returns (ok, stderr): the only
    way to see the errors and warnings the plugin posts."""
    code = ("import sys\nfrom pxr import Usd\n"
            "s = Usd.Stage.Open(sys.argv[1])\nsys.exit(0 if s else 1)\n")
    env = dict(os.environ)
    env.update(env_extra or {})
    p = subprocess.run([sys.executable, "-c", code, path], capture_output=True, text=True,
                       env=env)
    return p.returncode == 0, p.stderr


def flattened_usda(path):
    """The flattened stage as usda text, the way usdcat prints it."""
    stage = Usd.Stage.Open(path)
    if stage is None:
        raise RuntimeError("could not open " + path)
    return stage.ExportToString(addSourceFileComment=False)


def read_golden(path):
    with open(path, "r", encoding="utf-8", newline="") as f:
        return f.read()


# A number in usda text: not part of a name, a path or another number.
_NUMBER = re.compile(r"(?<![\w.])[-+]?(?:\d+\.?\d*|\.\d+)(?:[eE][-+]?\d+)?(?![\w.])")


# A list op written as `add` at the start of a line (`add references = ...`).
_ADD_LIST_OP = re.compile(r"^(\s*)add(?= [A-Za-z_])", re.M)


def same_list_ops(text):
    """`text` with each `add` list op written as `append`. OpenUSD 26.11
    writes the references of a flattened stage as `append references`, where
    26.08 wrote `add references`; both add the same items, so golden files
    compare equal with either."""
    return _ADD_LIST_OP.sub(r"\1append", text)


def same_usda(a, b, tol=1e-14):
    """True when two usda texts are equal up to the last digits of their
    non-integer numbers and the spelling of `add` list ops (same_list_ops):
    the texts with every number masked are equal,
    integers are equal, and other numbers differ by at most `tol` relative to
    max(1, |x|). Platforms print the same double with a different last digit
    when their maths libraries round differently (sin(pi / 4) is
    0.7071067811865475 or ...476), so golden files are compared this way."""
    a, b = same_list_ops(a), same_list_ops(b)
    if _NUMBER.sub("#", a) != _NUMBER.sub("#", b):
        return False
    for x, y in zip(_NUMBER.findall(a), _NUMBER.findall(b)):
        if x == y:
            continue
        if not any(c in x + y for c in ".eE"):
            return False  # integers are exact
        fx, fy = float(x), float(y)
        if abs(fx - fy) > tol * max(1.0, abs(fx), abs(fy)):
            return False
    return True


def update_golden_requested():
    """USD_SCENE_IMPORT_UPDATE_GOLDEN=1 rewrites golden files instead of
    comparing with them."""
    return bool(os.environ.get("USD_SCENE_IMPORT_UPDATE_GOLDEN"))


def write_golden(path, text):
    with open(path, "w", encoding="utf-8", newline="") as f:
        f.write(text)


# An absolute path in an asset value: @/x@, @C:/x@, @C:\x@ or @\\host\x@.
_ABSOLUTE_ASSET = re.compile(r"@(?:/|[A-Za-z]:[/\\]|\\\\)")


def portable_usda(source):
    """The flattened stage of `source` with the source's folder written as
    <DATA>: asset paths are absolute after flattening, and golden files must
    not depend on where the checkout is."""
    text = flattened_usda(source)
    folder = os.path.dirname(os.path.abspath(source))
    for spelling in (folder, folder.replace("\\", "/")):
        text = text.replace(spelling, "<DATA>")
    return text


def absolute_paths(text):
    """The lines of usda text that still hold an absolute asset path or the
    home folder; a golden file with one of them only matches on one machine."""
    home = os.path.expanduser("~")
    homes = {home, home.replace("\\", "/")} if len(home) > 1 else set()
    return [line.strip() for line in text.splitlines()
            if _ABSOLUTE_ASSET.search(line) or any(h in line for h in homes)]


def goldens_with_absolute_paths(folder):
    """{file name: absolute_paths} for the .usda files in `folder` that hold
    one, for golden files written by a test's own code."""
    found = {}
    for name in sorted(os.listdir(folder)):
        if name.endswith(".usda"):
            leaks = absolute_paths(read_golden(os.path.join(folder, name)))
            if leaks:
                found[name] = leaks[:3]
    return found


class StageTestCase(unittest.TestCase):
    def assertGolden(self, source, golden):
        """The flattened stage of `source` (portable_usda) equals the checked-in
        `golden` file (see assertGoldenText). A text with an absolute path is
        never written or accepted."""
        text = portable_usda(source)
        leaks = absolute_paths(text)
        self.assertFalse(leaks, "absolute paths in the flattened stage of %s: %s"
                         % (os.path.basename(source), leaks[:3]))
        self.assertGoldenText(text, golden)

    def assertGoldenText(self, text, golden):
        """`text` equals the golden file up to the last digits of non-integer
        numbers (same_usda). USD_SCENE_IMPORT_UPDATE_GOLDEN=1 rewrites the
        file instead."""
        if update_golden_requested():
            write_golden(golden, text)
        expected = read_golden(golden)
        if not same_usda(expected, text):
            self.assertEqual(expected, text)

    def assertVecClose(self, a, b, tol=1e-6, msg=None):
        a, b = list(a), list(b)
        self.assertEqual(len(a), len(b))
        err = max(abs(x - y) for x, y in zip(a, b))
        self.assertLessEqual(err, tol, msg or "%s != %s" % (a, b))


def run():
    unittest.main(verbosity=2)
