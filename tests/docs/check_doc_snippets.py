# Copyright 2025-2026 João Vítor Silva
# SPDX-License-Identifier: Apache-2.0

"""Checks the code blocks of the README and docs/*.md.

Every fenced code block has a marker comment on the line before it:

  <!-- snippet: <path> -->   the block is a verbatim run of lines of <path>
                             (relative to the repository), a file the test
                             suite builds or runs
  <!-- snippet: run -->      each line is a command run from the repository
                             root, which must exit with 0 (`python` is this
                             Python; `pwsh` lines run when PowerShell exists)
  <!-- snippet: run-usd -->  the same, for commands that need OpenUSD's Python
                             modules; run only with --usd
  <!-- snippet: manual -->   commands with placeholders (install paths), not
                             run here

A block without a marker is an error, so a new example is either tested or
marked as manual on purpose.

Usage: check_doc_snippets.py <repository> [--run] [--usd]
"""

import argparse
import os
import re
import shlex
import shutil
import subprocess
import sys

MARKER = re.compile(r"^<!--\s*snippet:\s*(\S+)\s*-->\s*$")
FENCE = re.compile(r"^(```+|~~~+)")


def read_lines(path):
    with open(path, "r", encoding="utf-8") as f:
        return f.read().splitlines()


def blocks(path):
    """Yields (line number, marker or None, block lines) for each fenced block."""
    lines = read_lines(path)
    i = 0
    while i < len(lines):
        m = FENCE.match(lines[i])
        if not m:
            i += 1
            continue
        fence = m.group(1)
        start = i
        marker = None
        j = start - 1
        while j >= 0 and not lines[j].strip():
            j -= 1
        if j >= 0:
            mm = MARKER.match(lines[j].strip())
            if mm:
                marker = mm.group(1)
        i += 1
        body = []
        while i < len(lines) and not lines[i].startswith(fence):
            body.append(lines[i])
            i += 1
        i += 1
        yield start + 1, marker, body


def contains_run(haystack, needle):
    n = len(needle)
    if n == 0:
        return False
    return any(haystack[k:k + n] == needle for k in range(len(haystack) - n + 1))


def powershell():
    for name in ("pwsh", "powershell"):
        exe = shutil.which(name)
        if exe:
            return [exe, "-NoProfile", "-ExecutionPolicy", "Bypass", "-File"]
    return None


def command(line):
    """The argument list for a documented command line, or None to skip it."""
    args = shlex.split(line, posix=True)
    if args[0] == "python":
        return [sys.executable] + args[1:]
    if args[0] == "pwsh":
        ps = powershell()
        return ps + args[1:] if ps else None
    return args


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("repository")
    parser.add_argument("--run", action="store_true", help="run the run blocks")
    parser.add_argument("--usd", action="store_true", help="also run the run-usd blocks")
    args = parser.parse_args()
    root = os.path.abspath(args.repository)

    pages = [os.path.join(root, "README.md")]
    docs = os.path.join(root, "docs")
    pages += sorted(os.path.join(docs, n) for n in os.listdir(docs) if n.endswith(".md"))
    pages.append(os.path.join(root, "CONTRIBUTING.md"))

    failures = []
    counts = {}
    for page in pages:
        name = os.path.relpath(page, root).replace(os.sep, "/")
        for line, marker, body in blocks(page):
            where = "%s:%d" % (name, line)
            kind = marker if marker in (None, "run", "run-usd", "manual") else "file"
            counts[kind] = counts.get(kind, 0) + 1
            if marker is None:
                failures.append(where + ": code block without a snippet marker")
            elif kind == "file":
                path = os.path.join(root, marker)
                if not os.path.isfile(path):
                    failures.append("%s: %s does not exist" % (where, marker))
                elif not contains_run(read_lines(path), body):
                    failures.append("%s: block is not a verbatim part of %s" % (where, marker))
            elif marker in ("run", "run-usd") and args.run and (marker == "run" or args.usd):
                for text in body:
                    if not text.strip() or text.lstrip().startswith("#"):
                        continue
                    cmd = command(text)
                    if cmd is None:
                        print("skip (no PowerShell): " + text)
                        continue
                    print("run: " + text, flush=True)
                    p = subprocess.run(cmd, cwd=root, capture_output=True, text=True)
                    if p.returncode != 0:
                        failures.append("%s: `%s` exited with %d\n%s%s" % (
                            where, text, p.returncode, p.stdout[-2000:], p.stderr[-2000:]))
    print("code blocks: " + ", ".join("%s %d" % kv for kv in sorted(counts.items(),
                                                                    key=lambda kv: str(kv[0]))))
    for f in failures:
        print("FAIL " + f)
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
