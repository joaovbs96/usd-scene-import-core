// Copyright 2025-2026 João Vítor Silva
// SPDX-License-Identifier: Apache-2.0

#include "usd_scene_import/io/math.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <utility>

namespace usd_scene_import {

namespace {

double Length(const Vec3& v) { return std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); }

bool Normalize(Vec3* v) {
  const double l = Length(*v);
  if (!(l > 0) || !std::isfinite(l)) return false;
  for (double& c : *v) c /= l;
  return true;
}

Vec3 Cross(const Vec3& a, const Vec3& b) {
  return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}

Mat4 Frame(const Vec3& x, const Vec3& y, const Vec3& z, const Vec3& t) {
  return {x[0], x[1], x[2], 0, y[0], y[1], y[2], 0, z[0], z[1], z[2], 0, t[0], t[1], t[2], 1};
}

}  // namespace

Mat4 Mat4Identity() { return {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}; }

Mat4 Mat4Multiply(const Mat4& a, const Mat4& b) {
  Mat4 out{};
  for (int c = 0; c < 4; ++c)
    for (int r = 0; r < 4; ++r)
      out[c * 4 + r] = a[r] * b[c * 4] + a[4 + r] * b[c * 4 + 1] + a[8 + r] * b[c * 4 + 2] +
                       a[12 + r] * b[c * 4 + 3];
  return out;
}

bool Mat4Invert(const Mat4& m, Mat4* out) {
  Mat4 inv;
  inv[0] = m[5] * m[10] * m[15] - m[5] * m[11] * m[14] - m[9] * m[6] * m[15] +
           m[9] * m[7] * m[14] + m[13] * m[6] * m[11] - m[13] * m[7] * m[10];
  inv[4] = -m[4] * m[10] * m[15] + m[4] * m[11] * m[14] + m[8] * m[6] * m[15] -
           m[8] * m[7] * m[14] - m[12] * m[6] * m[11] + m[12] * m[7] * m[10];
  inv[8] = m[4] * m[9] * m[15] - m[4] * m[11] * m[13] - m[8] * m[5] * m[15] +
           m[8] * m[7] * m[13] + m[12] * m[5] * m[11] - m[12] * m[7] * m[9];
  inv[12] = -m[4] * m[9] * m[14] + m[4] * m[10] * m[13] + m[8] * m[5] * m[14] -
            m[8] * m[6] * m[13] - m[12] * m[5] * m[10] + m[12] * m[6] * m[9];
  inv[1] = -m[1] * m[10] * m[15] + m[1] * m[11] * m[14] + m[9] * m[2] * m[15] -
           m[9] * m[3] * m[14] - m[13] * m[2] * m[11] + m[13] * m[3] * m[10];
  inv[5] = m[0] * m[10] * m[15] - m[0] * m[11] * m[14] - m[8] * m[2] * m[15] +
           m[8] * m[3] * m[14] + m[12] * m[2] * m[11] - m[12] * m[3] * m[10];
  inv[9] = -m[0] * m[9] * m[15] + m[0] * m[11] * m[13] + m[8] * m[1] * m[15] -
           m[8] * m[3] * m[13] - m[12] * m[1] * m[11] + m[12] * m[3] * m[9];
  inv[13] = m[0] * m[9] * m[14] - m[0] * m[10] * m[13] - m[8] * m[1] * m[14] +
            m[8] * m[2] * m[13] + m[12] * m[1] * m[10] - m[12] * m[2] * m[9];
  inv[2] = m[1] * m[6] * m[15] - m[1] * m[7] * m[14] - m[5] * m[2] * m[15] +
           m[5] * m[3] * m[14] + m[13] * m[2] * m[7] - m[13] * m[3] * m[6];
  inv[6] = -m[0] * m[6] * m[15] + m[0] * m[7] * m[14] + m[4] * m[2] * m[15] -
           m[4] * m[3] * m[14] - m[12] * m[2] * m[7] + m[12] * m[3] * m[6];
  inv[10] = m[0] * m[5] * m[15] - m[0] * m[7] * m[13] - m[4] * m[1] * m[15] +
            m[4] * m[3] * m[13] + m[12] * m[1] * m[7] - m[12] * m[3] * m[5];
  inv[14] = -m[0] * m[5] * m[14] + m[0] * m[6] * m[13] + m[4] * m[1] * m[14] -
            m[4] * m[2] * m[13] - m[12] * m[1] * m[6] + m[12] * m[2] * m[5];
  inv[3] = -m[1] * m[6] * m[11] + m[1] * m[7] * m[10] + m[5] * m[2] * m[11] -
           m[5] * m[3] * m[10] - m[9] * m[2] * m[7] + m[9] * m[3] * m[6];
  inv[7] = m[0] * m[6] * m[11] - m[0] * m[7] * m[10] - m[4] * m[2] * m[11] +
           m[4] * m[3] * m[10] + m[8] * m[2] * m[7] - m[8] * m[3] * m[6];
  inv[11] = -m[0] * m[5] * m[11] + m[0] * m[7] * m[9] + m[4] * m[1] * m[11] -
            m[4] * m[3] * m[9] - m[8] * m[1] * m[7] + m[8] * m[3] * m[5];
  inv[15] = m[0] * m[5] * m[10] - m[0] * m[6] * m[9] - m[4] * m[1] * m[10] +
            m[4] * m[2] * m[9] + m[8] * m[1] * m[6] - m[8] * m[2] * m[5];
  const double det = m[0] * inv[0] + m[1] * inv[4] + m[2] * inv[8] + m[3] * inv[12];
  if (det == 0 || !std::isfinite(det)) return false;
  for (double& v : inv) v /= det;
  *out = inv;
  return true;
}

double Mat3Determinant(const Mat4& m) {
  return m[0] * (m[5] * m[10] - m[9] * m[6]) - m[4] * (m[1] * m[10] - m[9] * m[2]) +
         m[8] * (m[1] * m[6] - m[5] * m[2]);
}

Mat4 TranslateMatrix(double x, double y, double z) {
  return {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, x, y, z, 1};
}

Mat4 ScaleMatrix(double x, double y, double z) {
  return {x, 0, 0, 0, 0, y, 0, 0, 0, 0, z, 0, 0, 0, 0, 1};
}

Mat4 RotateMatrix(double degrees, double ax, double ay, double az) {
  Vec3 a{ax, ay, az};
  if (!Normalize(&a)) a = {0, 0, 1};
  const double x = a[0], y = a[1], z = a[2];
  const double t = degrees * kPi / 180.0;
  const double s = std::sin(t), c = std::cos(t);
  return {x * x + (1 - x * x) * c, x * y * (1 - c) + z * s, x * z * (1 - c) - y * s, 0,
          x * y * (1 - c) - z * s, y * y + (1 - y * y) * c, y * z * (1 - c) + x * s, 0,
          x * z * (1 - c) + y * s, y * z * (1 - c) - x * s, z * z + (1 - z * z) * c, 0,
          0,                       0,                       0,                       1};
}

Vec3 TransformPoint(const Mat4& m, const Vec3& p) {
  const double w = m[3] * p[0] + m[7] * p[1] + m[11] * p[2] + m[15];
  const double d = w != 0 ? w : 1.0;
  return {(m[0] * p[0] + m[4] * p[1] + m[8] * p[2] + m[12]) / d,
          (m[1] * p[0] + m[5] * p[1] + m[9] * p[2] + m[13]) / d,
          (m[2] * p[0] + m[6] * p[1] + m[10] * p[2] + m[14]) / d};
}

Vec3 TransformDirection(const Mat4& m, const Vec3& d) {
  return {m[0] * d[0] + m[4] * d[1] + m[8] * d[2], m[1] * d[0] + m[5] * d[1] + m[9] * d[2],
          m[2] * d[0] + m[6] * d[1] + m[10] * d[2]};
}

bool MitsubaLookAt(const Vec3& origin, const Vec3& target, const Vec3* up, Mat4* out) {
  Vec3 dir{target[0] - origin[0], target[1] - origin[1], target[2] - origin[2]};
  if (!Normalize(&dir)) return false;
  Vec3 left{0, 0, 0};
  bool have_left = false;
  if (up) {
    left = Cross(*up, dir);
    have_left = Normalize(&left);
  }
  if (!have_left) {
    // No up vector, or one parallel to the direction: pick an orthogonal one.
    const Vec3 alt = std::fabs(dir[1]) < 0.9 ? Vec3{0, 1, 0} : Vec3{1, 0, 0};
    left = Cross(alt, dir);
    Normalize(&left);
  }
  *out = Frame(left, Cross(dir, left), dir, origin);
  return true;
}

bool PbrtLookAt(const Vec3& eye, const Vec3& look, const Vec3& up, Mat4* cameraFromWorld) {
  Vec3 dir{look[0] - eye[0], look[1] - eye[1], look[2] - eye[2]};
  Vec3 u = up;
  if (!Normalize(&dir) || !Normalize(&u)) return false;
  Vec3 right = Cross(u, dir);
  if (!Normalize(&right)) return false;
  return Mat4Invert(Frame(right, Cross(dir, right), dir, eye), cameraFromWorld);
}

Handedness PbrtHandedness(const Mat4& cameraFromWorld) {
  Handedness h;
  h.mirror = Mat3Determinant(cameraFromWorld) > 0;
  if (h.mirror) h.matrix = ScaleMatrix(1, 1, -1);
  return h;
}

Mat4 MitsubaCameraToUsd(const Mat4& toWorld) {
  Mat4 m = Mat4Multiply(toWorld, ScaleMatrix(-1, 1, -1));
  const double sign = Mat3Determinant(m) < 0 ? -1 : 1;
  for (int c = 0; c < 3; ++c) {
    double len = std::sqrt(m[c * 4] * m[c * 4] + m[c * 4 + 1] * m[c * 4 + 1] +
                           m[c * 4 + 2] * m[c * 4 + 2]);
    if (len == 0) len = 1;
    if (c == 0) len *= sign;
    for (int r = 0; r < 3; ++r) m[c * 4 + r] /= len;
  }
  return m;
}

bool PbrtCameraToUsd(const Mat4& cameraFromWorld, const Mat4& worldMirror, Mat4* out) {
  Mat4 worldFromCamera;
  if (!Mat4Invert(cameraFromWorld, &worldFromCamera)) return false;
  *out = Mat4Multiply(Mat4Multiply(worldMirror, worldFromCamera), ScaleMatrix(1, 1, -1));
  return true;
}

CameraLens LensForFov(double fov_degrees, double aspect, FovAxis axis) {
  const double a = std::isfinite(aspect) && aspect > 0 ? aspect : 1280.0 / 720.0;
  const bool valid_fov = std::isfinite(fov_degrees) && fov_degrees > 0 && fov_degrees < 180;
  const double fov = (valid_fov ? fov_degrees : 90.0) * kPi / 180.0;
  CameraLens lens;
  lens.horizontal_aperture = 36;
  lens.vertical_aperture = lens.horizontal_aperture / a;
  double span = lens.horizontal_aperture;
  switch (axis) {
    case FovAxis::kX: break;
    case FovAxis::kY: span = lens.vertical_aperture; break;
    case FovAxis::kDiagonal:
      span = std::hypot(lens.horizontal_aperture, lens.vertical_aperture);
      break;
    case FovAxis::kSmaller:
      span = std::min(lens.horizontal_aperture, lens.vertical_aperture);
      break;
    case FovAxis::kLarger:
      span = std::max(lens.horizontal_aperture, lens.vertical_aperture);
      break;
  }
  lens.focal_length = span / 2 / std::tan(fov / 2);
  return lens;
}

CameraLens OrthographicLens(double width, double height) {
  auto valid = [](double v) { return std::isfinite(v) && v > 0 ? v : 2.0; };
  CameraLens lens;
  lens.horizontal_aperture = 10.0 * valid(width);
  lens.vertical_aperture = 10.0 * valid(height);
  lens.focal_length = 50;
  return lens;
}

double FovFromFocalLength35mm(double focal_length_mm) {
  const double f = focal_length_mm > 0 ? focal_length_mm : 50.0;
  return 2 * std::atan(std::hypot(36.0, 24.0) / (2 * f)) * 180.0 / kPi;
}

bool BakeMeshTransform(const std::vector<Vec3>& positions, const std::vector<Vec3>& normals,
                       const std::vector<int>& indices, const Mat4& matrix,
                       bool reverse_orientation, BakedMesh* out) {
  Mat4 inv;
  if (!Mat4Invert(matrix, &inv)) return false;
  BakedMesh r;
  r.positions.reserve(positions.size());
  for (const Vec3& p : positions) r.positions.push_back(TransformPoint(matrix, p));
  if (normals.size() == positions.size() && !normals.empty()) {
    const double sign = reverse_orientation ? -1.0 : 1.0;
    r.normals.reserve(normals.size());
    for (const Vec3& n : normals) {
      // Normals use the inverse transpose.
      Vec3 t{inv[0] * n[0] + inv[1] * n[1] + inv[2] * n[2],
             inv[4] * n[0] + inv[5] * n[1] + inv[6] * n[2],
             inv[8] * n[0] + inv[9] * n[1] + inv[10] * n[2]};
      if (!Normalize(&t)) t = {0, 0, 0};
      r.normals.push_back({sign * t[0], sign * t[1], sign * t[2]});
    }
  }
  r.flipped = (Mat3Determinant(matrix) < 0) != reverse_orientation;
  r.indices = indices;
  if (r.flipped)
    for (size_t i = 0; i + 2 < r.indices.size(); i += 3)
      std::swap(r.indices[i + 1], r.indices[i + 2]);
  *out = std::move(r);
  return true;
}

bool UpAxisConversion(char from, char to, double scale, Mat4* out) {
  if ((from != 'Y' && from != 'Z') || (to != 'Y' && to != 'Z') || !(scale > 0)) return false;
  Mat4 rot = Mat4Identity();
  // Z up to Y up turns the old +Z (up) into +Y: a quarter turn about -X.
  if (from == 'Z' && to == 'Y') rot = RotateMatrix(-90, 1, 0, 0);
  if (from == 'Y' && to == 'Z') rot = RotateMatrix(90, 1, 0, 0);
  *out = Mat4Multiply(ScaleMatrix(scale, scale, scale), rot);
  return true;
}

Mat4 LightFrame(const Mat4& m, bool flip_axis, bool* mirrored) {
  Vec3 x{m[0], m[1], m[2]}, z{m[8], m[9], m[10]};
  const bool mirror = Mat3Determinant(m) < 0;
  if (mirrored) *mirrored = mirror;
  Normalize(&x);
  Normalize(&z);
  if (mirror) x = {-x[0], -x[1], -x[2]};
  // An orthonormal right-handed frame from x and z (y follows).
  Vec3 y = Cross(z, x);
  Normalize(&y);
  z = Cross(x, y);
  Normalize(&z);
  if (flip_axis) {
    y = {-y[0], -y[1], -y[2]};
    z = {-z[0], -z[1], -z[2]};
  }
  return Frame(x, y, z, {m[12], m[13], m[14]});
}

}  // namespace usd_scene_import
