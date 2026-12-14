// Copyright 2025-2026 João Vítor Silva
// SPDX-License-Identifier: Apache-2.0
//
// A bounded in-process cache of computed byte strings (for example generated
// images served from memory). No OpenUSD here.
//
// Thread safe. A key that is being computed is computed once: other threads
// asking for it wait for the result. Failures are cached too (under the same
// key, with the error text), so a bad input is not decoded again and again.
// The least recently used entries are dropped when the total size or the entry
// count is over the bound; a value larger than the whole budget is returned
// to the caller but not kept.

#ifndef USD_SCENE_IMPORT_IO_BYTE_CACHE_H
#define USD_SCENE_IMPORT_IO_BYTE_CACHE_H

#include <condition_variable>
#include <cstddef>
#include <functional>
#include <list>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>

namespace usd_scene_import {

struct CachedBytes {
  std::shared_ptr<const std::string> bytes;  // null on failure
  std::string error;                         // set on failure
};

class BoundedByteCache {
 public:
  BoundedByteCache(size_t max_bytes, size_t max_entries)
      : max_bytes_(max_bytes), max_entries_(max_entries) {}

  // The value for `key`, computed with `make` when it is not cached. `*computed`
  // (optional) tells whether this call ran `make`.
  CachedBytes GetOrCreate(const std::string& key, const std::function<CachedBytes()>& make,
                          bool* computed = nullptr);

  size_t EntryCount() const;
  size_t TotalBytes() const;
  void Clear();

 private:
  struct Entry {
    CachedBytes value;
    bool ready = false;
    std::list<std::string>::iterator order;  // position in `order_`, most recent first
  };

  void Trim();  // callers hold mutex_

  const size_t max_bytes_;
  const size_t max_entries_;
  mutable std::mutex mutex_;
  std::condition_variable ready_;
  std::unordered_map<std::string, Entry> entries_;
  std::list<std::string> order_;
  size_t total_bytes_ = 0;
};

}  // namespace usd_scene_import

#endif  // USD_SCENE_IMPORT_IO_BYTE_CACHE_H
