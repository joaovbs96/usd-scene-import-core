# Contributing

Bug reports, test scenes, documentation fixes and code are welcome. Report
security problems privately ([SECURITY.md](SECURITY.md)).

## Bugs

Open an issue with the command or plugin, the input file type, your platform,
compiler, OpenUSD version and commit, the output, and a small reproducing file
if you can share one.

## Changes

Build and test as in [docs/building.md](docs/building.md); run the whole suite:

<!-- snippet: manual -->
```
ctest --test-dir build -C Release --output-on-failure
```

- Code that needs no OpenUSD goes in the `io` library (bytes in, plain data and
  `Problems` out); OpenUSD code in the `usd` library. New `.cpp` files are added
  to `CMakeLists.txt` by hand.
- Record unsupported or invalid elements with `AddDropped` or
  `ReportUnsupported`; messages do not quote file content.
- Author materials through `SurfaceSpec` and read files only through
  `io/file_read.h` ([conventions](docs/conventions.md)).
- Behaviour shared by two plugins belongs here; one format's behaviour stays in
  its plugin.
- Add tests in `tests/unit/` (`io_*`, `usd_*`) or `tests/python/`. Update
  `tests/data/authoring_golden.usda` with any change to authored output.
- Every code block in the docs has a snippet marker checked by `docs_snippets`;
  change an example file and its block together.
- C++17, no new dependencies, an SPDX header in each source file. Do not edit
  `third_party/`.

Small commits with short imperative subjects; one topic per pull request, with
how you tested it. No unrelated line-ending changes, local paths or private
notes. Contributions are licensed under the [Apache License 2.0](LICENSE).
