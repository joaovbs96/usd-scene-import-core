// Copyright 2025-2026 João Vítor Silva
// SPDX-License-Identifier: Apache-2.0

#include "usd_scene_import/usd/convert.h"

PXR_NAMESPACE_USING_DIRECTIVE

namespace usd_scene_import {

GfMatrix4d ToGf(const Mat4& m) {
  return GfMatrix4d(m[0], m[1], m[2], m[3], m[4], m[5], m[6], m[7], m[8], m[9], m[10], m[11],
                    m[12], m[13], m[14], m[15]);
}

Mat4 FromGf(const GfMatrix4d& m) {
  const double* d = m.GetArray();
  Mat4 out;
  for (int i = 0; i < 16; ++i) out[i] = d[i];
  return out;
}

GfVec3d ToGf(const Vec3& v) { return GfVec3d(v[0], v[1], v[2]); }

namespace {
Vec3 ToArray(const GfVec3d& v) { return {v[0], v[1], v[2]}; }
}  // namespace

bool MitsubaLookAtGf(const GfVec3d& origin, const GfVec3d& target, const GfVec3d* up,
                     GfMatrix4d* out) {
  Mat4 m;
  Vec3 u;
  if (up) u = ToArray(*up);
  if (!MitsubaLookAt(ToArray(origin), ToArray(target), up ? &u : nullptr, &m)) return false;
  *out = ToGf(m);
  return true;
}

bool PbrtLookAtGf(const GfVec3d& eye, const GfVec3d& look, const GfVec3d& up,
                  GfMatrix4d* cameraFromWorld) {
  Mat4 m;
  if (!PbrtLookAt(ToArray(eye), ToArray(look), ToArray(up), &m)) return false;
  *cameraFromWorld = ToGf(m);
  return true;
}

}  // namespace usd_scene_import
