// Copyright 2025-2026 João Vítor Silva
// SPDX-License-Identifier: Apache-2.0
//
// A read-only std::istream over bytes in memory, without a copy, for the
// vendored readers that take a stream. Internal to the io library.

#ifndef USD_SCENE_IMPORT_IO_MEMORY_STREAM_H
#define USD_SCENE_IMPORT_IO_MEMORY_STREAM_H

#include <istream>
#include <locale>
#include <streambuf>
#include <string_view>

namespace usd_scene_import {

class MemoryBuffer : public std::streambuf {
 public:
  explicit MemoryBuffer(std::string_view bytes) {
    char* begin = const_cast<char*>(bytes.data());  // never written: no put area
    setg(begin, begin, begin + bytes.size());
  }

 protected:
  pos_type seekoff(off_type off, std::ios_base::seekdir dir,
                   std::ios_base::openmode which) override {
    if (!(which & std::ios_base::in)) return pos_type(off_type(-1));
    off_type base = 0;
    if (dir == std::ios_base::cur) base = gptr() - eback();
    else if (dir == std::ios_base::end) base = egptr() - eback();
    const off_type target = base + off;
    if (target < 0 || target > egptr() - eback()) return pos_type(off_type(-1));
    setg(eback(), eback() + target, egptr());
    return pos_type(target);
  }
  pos_type seekpos(pos_type pos, std::ios_base::openmode which) override {
    return seekoff(off_type(pos), std::ios_base::beg, which);
  }
};

// The stream reads numbers in the "C" locale whatever the process locale is.
class MemoryStream : public std::istream {
 public:
  explicit MemoryStream(std::string_view bytes) : std::istream(nullptr), buffer_(bytes) {
    rdbuf(&buffer_);
    imbue(std::locale::classic());
  }

 private:
  MemoryBuffer buffer_;
};

}  // namespace usd_scene_import

#endif  // USD_SCENE_IMPORT_IO_MEMORY_STREAM_H
