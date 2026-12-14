# Third-party code

Vendored sources. Never edit them in place; update by replacing the files with
a new upstream release and changing this table.

| Library | Version | Licence | Files kept |
| --- | --- | --- | --- |
| pugixml | 1.16 | MIT (`pugixml/LICENSE.md`) | `src/pugixml.cpp`, `src/pugixml.hpp`, `src/pugiconfig.hpp`, `LICENSE.md`, `readme.txt` |
| [tinyobjloader](https://github.com/tinyobjloader/tinyobjloader) | v2.0.1 | MIT (`tinyobjloader/LICENSE`); embeds fast_float 8.0.2 (MIT / Apache-2.0 / BSL-1.0; `tinyobjloader/fast_float/`) | `tiny_obj_loader.h`, `LICENSE` |
| [fast_float](https://github.com/fastfloat/fast_float) (embedded in `tiny_obj_loader.h`) | v8.0.2 | MIT, Apache-2.0 or BSL-1.0 (`tinyobjloader/fast_float/`) | `fast_float/LICENSE-MIT`, `fast_float/LICENSE-APACHE`, `fast_float/LICENSE-BOOST` (upstream commit `50a80a73ab2ab256ba1c3bf86923ddd8b4202bc7`) |
| [tinyply](https://github.com/ddiakopoulos/tinyply) | 3.0 | Public domain, or the 2-clause BSD licence where that is not recognised (stated in `tinyply.h`; the release has no licence file) | `tinyply.h` |
| [stb](https://github.com/nothings/stb) | commit `02a8d3580267023643d9dd1471e1a6a3a7ee0671` (stb_image 2.30, stb_image_write 1.16) | Public domain or MIT (`stb/LICENSE`) | `stb_image.h`, `stb_image_write.h`, `LICENSE` |
| [tinyexr](https://github.com/syoyo/tinyexr) | v1.0.13 | BSD-3-Clause (`tinyexr/LICENSE`); includes OpenEXR code by Industrial Light & Magic (BSD-3-Clause, notice in `tinyexr.h`) | `tinyexr.h`, `exr_reader.hh`, `streamreader.hh`, `LICENSE` |
| [miniz](https://github.com/richgel999/miniz) (from tinyexr v1.0.13) | 11.0.2 | MIT (`tinyexr/deps/miniz/LICENSE`); built only when zlib is not found | `deps/miniz/miniz.c`, `deps/miniz/miniz.h`, `deps/miniz/LICENSE` |

pugixml is built as a static library (`usd_scene_import_pugixml`) that a plugin
links when it parses XML. No configuration macro is changed.

The header-only readers are compiled into the io library, each implementation
in one source file, and are private to it (system includes):

- tinyobjloader in `src/io/mesh.cpp` (the OBJ reader, through its callback
  API). `TINYOBJLOADER_STREAM_READER_MAX_BYTES` is set to the mesh size limit.
- tinyply in `src/io/ply.cpp` (the body of PLY files).
- stb_image and stb_image_write in `src/io/stb_image.cpp`, with
  `STBI_ONLY_HDR`, `STBI_NO_STDIO` and `STBI_WRITE_NO_STDIO` (the Radiance
  .hdr reader and writer in `src/io/rgbe.cpp`).

A plugin that decodes other formats with stb_image (usd-pbrt reads PNG alpha)
includes it through the header-only target `usd_scene_import_stb` and defines
the implementation in its own source file with `STB_IMAGE_STATIC`, so that its
functions stay private to that file.

stb is pinned at the last commit whose stb_image decodes RGBE as
`mantissa * 2^(exponent - 136)`, the decoding of the stb_image in OpenUSD's
Hio. Later commits reconstruct at the centre of the mantissa step (adding half
a step), which would change every decoded pixel and no longer match the
rounding of the writer.

tinyexr is the OpenEXR reader of the io library (`src/io/exr.cpp`); its
implementation is built once in `src/io/tinyexr_impl.cpp` as the static library
`usd_scene_import_tinyexr`, with PIZ on, ZFP, threads and OpenMP off. ZIP, ZIPS
and PXR24 data are inflated by zlib when the build finds it, otherwise by the
miniz that tinyexr ships in `deps/miniz`. The 3.x releases are a different
library (a C API with more dependencies); v1.0.13 is the last release of the
single-header line. It does not decode DWAA, DWAB or HTJ2K data.

SHA-256 of the kept sources:

- `pugiconfig.hpp` `bb850147d60510fc37f09748cbd53f48b1803ba4399fb2c1c82d6c132b60f596`
- `pugixml.cpp` `04cdc6bde588039e7e3f2af195a6cdad33303b2db39568067fa5ce55e0b723c9`
- `pugixml.hpp` `c66f1be9bdd4f1265629d699bbbcc4ba60eda2fe45d04d0493f2b5ed22e3f626`
- `tinyobjloader/tiny_obj_loader.h` `1d2179c6e2b477fffbe586d046d3fde02dcafe8dd4125eff61bd1d7201e62d15`
- `tinyply/tinyply.h` `69b5e52bce3cc2985530b775e15292aad0824ea3987cb3d419b09339bc06e9d0`
- `stb/stb_image.h` `fa989ea4f1f84dca22b7bbefdd3f0cbf4528f74798c9ad3d1dbf644c15da3b40`
- `stb/stb_image_write.h` `ffaa14902c432de4ffb01c8a11003d46fae8d5aeb24f7746e2e48016186d0521`
- `tinyexr/tinyexr.h` `56e041e8ca7e76748d1730790b11c5f5daa5fe03c18cf371ded1e672bec49dbb`
- `tinyexr/exr_reader.hh` `9e0bfef0487b9c3082165b2a637c75ef91d9fcc4aa55a5f32eb97f77db19f99b`
- `tinyexr/streamreader.hh` `81f2d1502930ca9ca9957e7607c2a7924d3ef2fe4b08b1a4001245dc6d3fefb6`
- `tinyexr/deps/miniz/miniz.c` `8756860e8ab4d8c6942e12496b8081cfd291442cdbc6d13dba4b993905128872`
- `tinyexr/deps/miniz/miniz.h` `295d1a0041aea09609598c0f1f35c1977ca05ad662acbadcfdaac44c140af37b`
