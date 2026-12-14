// Copyright 2025-2026 João Vítor Silva
// SPDX-License-Identifier: Apache-2.0

#include "usd_scene_import/usd/memory_asset.h"

#include <algorithm>
#include <cstring>
#include <utility>

PXR_NAMESPACE_USING_DIRECTIVE

namespace usd_scene_import {

namespace {

class MemoryAsset final : public ArAsset {
 public:
  explicit MemoryAsset(std::shared_ptr<const std::string> bytes) : bytes_(std::move(bytes)) {}

  size_t GetSize() const override { return bytes_->size(); }

  std::shared_ptr<const char> GetBuffer() const override {
    // An aliasing pointer: it keeps the whole string alive.
    return std::shared_ptr<const char>(bytes_, bytes_->data());
  }

  size_t Read(void* buffer, size_t count, size_t offset) const override {
    if (offset > bytes_->size()) return 0;
    const size_t n = std::min(count, bytes_->size() - offset);
    if (n > 0) std::memcpy(buffer, bytes_->data() + offset, n);
    return n;
  }

  std::pair<FILE*, size_t> GetFileUnsafe() const override { return {nullptr, 0}; }

  std::shared_ptr<ArAsset> GetDetachedAsset() const override {
    // The bytes are immutable and in memory already.
    return std::make_shared<MemoryAsset>(bytes_);
  }

 private:
  std::shared_ptr<const std::string> bytes_;
};

}  // namespace

std::shared_ptr<ArAsset> MakeMemoryAsset(std::shared_ptr<const std::string> bytes) {
  if (!bytes) return nullptr;
  return std::make_shared<MemoryAsset>(std::move(bytes));
}

}  // namespace usd_scene_import
