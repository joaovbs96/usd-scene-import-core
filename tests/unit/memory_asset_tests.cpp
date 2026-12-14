// Copyright 2025-2026 João Vítor Silva
// SPDX-License-Identifier: Apache-2.0
//
// The in-memory ArAsset.

#include <cstring>
#include <memory>
#include <string>

#include "test_support.h"
#include "usd_scene_import/usd/memory_asset.h"

PXR_NAMESPACE_USING_DIRECTIVE
using usd_scene_import::MakeMemoryAsset;

TEST(AMemoryAssetServesItsBytes) {
  auto bytes = std::make_shared<const std::string>("0123456789");
  std::shared_ptr<ArAsset> asset = MakeMemoryAsset(bytes);
  CHECK(asset != nullptr);
  CHECK_EQ(asset->GetSize(), size_t(10));
  char buffer[16] = {};
  CHECK_EQ(asset->Read(buffer, 4, 3), size_t(4));
  CHECK(std::memcmp(buffer, "3456", 4) == 0);
  CHECK_EQ(asset->Read(buffer, 100, 8), size_t(2));  // clipped to the end
  CHECK_EQ(asset->Read(buffer, 1, 10), size_t(0));   // at the end
  CHECK_EQ(asset->Read(buffer, 1, 11), size_t(0));   // past the end
  const std::shared_ptr<const char> view = asset->GetBuffer();
  CHECK(view && std::memcmp(view.get(), "0123456789", 10) == 0);
  CHECK(asset->GetFileUnsafe().first == nullptr);
}

TEST(TheBytesStayAliveWhileAnythingUsesThem) {
  std::shared_ptr<const char> view;
  std::shared_ptr<ArAsset> detached;
  {
    auto bytes = std::make_shared<const std::string>(std::string(1000, 'q'));
    std::shared_ptr<ArAsset> asset = MakeMemoryAsset(bytes);
    view = asset->GetBuffer();
    detached = asset->GetDetachedAsset();
  }
  CHECK(view.get()[999] == 'q');
  CHECK_EQ(detached->GetSize(), size_t(1000));
  CHECK(MakeMemoryAsset(nullptr) == nullptr);
}

int main() { return RUN_ALL_TESTS(); }
