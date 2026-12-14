// Copyright 2025-2026 João Vítor Silva
// SPDX-License-Identifier: Apache-2.0

#include "usd_scene_import/io/byte_cache.h"

namespace usd_scene_import {

CachedBytes BoundedByteCache::GetOrCreate(const std::string& key,
                                          const std::function<CachedBytes()>& make,
                                          bool* computed) {
  if (computed) *computed = false;
  std::unique_lock<std::mutex> lock(mutex_);
  for (;;) {
    auto it = entries_.find(key);
    if (it == entries_.end()) break;
    if (it->second.ready) {
      order_.splice(order_.begin(), order_, it->second.order);  // most recent
      return it->second.value;
    }
    ready_.wait(lock);  // another thread is computing this key
  }
  entries_[key];  // reserve the key: not ready, not in the order list
  lock.unlock();

  CachedBytes value;
  try {
    value = make();
  } catch (...) {
    lock.lock();
    entries_.erase(key);
    ready_.notify_all();
    throw;
  }
  if (computed) *computed = true;

  lock.lock();
  const size_t size = value.bytes ? value.bytes->size() : 0;
  if (size > max_bytes_) {
    // Too large to keep: hand it over and forget the key.
    entries_.erase(key);
  } else {
    Entry& entry = entries_[key];
    entry.value = value;
    entry.ready = true;
    order_.push_front(key);
    entry.order = order_.begin();
    total_bytes_ += size;
    Trim();
  }
  ready_.notify_all();
  return value;
}

void BoundedByteCache::Trim() {
  while (!order_.empty() && (total_bytes_ > max_bytes_ || order_.size() > max_entries_)) {
    const std::string victim = order_.back();
    order_.pop_back();
    auto it = entries_.find(victim);
    if (it != entries_.end()) {
      total_bytes_ -= it->second.value.bytes ? it->second.value.bytes->size() : 0;
      entries_.erase(it);
    }
  }
}

size_t BoundedByteCache::EntryCount() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return order_.size();
}

size_t BoundedByteCache::TotalBytes() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return total_bytes_;
}

void BoundedByteCache::Clear() {
  std::lock_guard<std::mutex> lock(mutex_);
  // Entries being computed stay reserved; ready ones go.
  for (auto it = entries_.begin(); it != entries_.end();) {
    if (it->second.ready) it = entries_.erase(it);
    else ++it;
  }
  order_.clear();
  total_bytes_ = 0;
}

}  // namespace usd_scene_import
