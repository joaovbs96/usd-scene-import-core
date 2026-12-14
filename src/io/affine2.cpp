// Copyright 2025-2026 João Vítor Silva
// SPDX-License-Identifier: Apache-2.0

#include "usd_scene_import/io/affine2.h"

namespace usd_scene_import {

bool IsIdentity(const Affine2& m) {
  return m.a == 1 && m.b == 0 && m.c == 0 && m.d == 1 && m.e == 0 && m.f == 0;
}

Affine2 ScaleOffset(double scale_u, double scale_v, double offset_u, double offset_v) {
  Affine2 r;
  r.a = scale_u;
  r.d = scale_v;
  r.e = offset_u;
  r.f = offset_v;
  return r;
}

Affine2 Compose(const Affine2& p, const Affine2& q) {
  Affine2 r;
  r.a = p.a * q.a + p.c * q.b;
  r.b = p.b * q.a + p.d * q.b;
  r.c = p.a * q.c + p.c * q.d;
  r.d = p.b * q.c + p.d * q.d;
  r.e = p.a * q.e + p.c * q.f + p.e;
  r.f = p.b * q.e + p.d * q.f + p.f;
  return r;
}

Affine2 AffineFromMat4(const Mat4& m) {
  // Mat4 is column-major: element (row r, column c) is m[c * 4 + r].
  Affine2 r;
  r.a = m[0];
  r.b = m[1];
  r.c = m[4];
  r.d = m[5];
  r.e = m[12];
  r.f = m[13];
  return r;
}

Affine2 FlipV() {
  Affine2 r;
  r.d = -1;
  r.f = 1;
  return r;
}

}  // namespace usd_scene_import
