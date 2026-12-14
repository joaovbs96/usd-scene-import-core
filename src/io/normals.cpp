// Copyright 2025-2026 João Vítor Silva
// SPDX-License-Identifier: Apache-2.0

#include "usd_scene_import/io/normals.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <unordered_map>
#include <utility>
#include <vector>

namespace usd_scene_import {

namespace {

using Vec3 = std::array<double, 3>;

struct PointKeyHash {
  size_t operator()(const std::array<uint32_t, 3>& b) const {
    size_t h = b[0];
    h = h * 1000003u ^ b[1];
    h = h * 1000003u ^ b[2];
    return h;
  }
};

double Dot(const Vec3& a, const Vec3& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
double Length(const Vec3& a) { return std::sqrt(Dot(a, a)); }
Vec3 Sub(const std::array<float, 3>& a, const std::array<float, 3>& b) {
  return {double(a[0]) - b[0], double(a[1]) - b[1], double(a[2]) - b[2]};
}

struct Incident {
  int face;
  double weight;  // interior angle at the position
};

// The unit normal the file gave for a corner or a face, if it gave one.
bool FileNormalOf(const MeshData& mesh, size_t face, size_t corner, Vec3* out) {
  const size_t i = mesh.normals_per_corner ? corner : face;
  if (i < mesh.normals.size()) {
    const auto& fn = mesh.normals[i];
    const Vec3 v{fn[0], fn[1], fn[2]};
    const double l = Length(v);
    if (std::isfinite(l) && std::abs(l - 1.0) < 1e-3) {
      *out = v;
      return true;
    }
  }
  return false;
}

// The unit normal the file gave for a corner or a face, or +Z.
Vec3 FileNormal(const MeshData& mesh, size_t face, size_t corner) {
  Vec3 v;
  return FileNormalOf(mesh, face, corner, &v) ? v : Vec3{0, 0, 1};
}

}  // namespace

int SmoothNormals(MeshData* mesh, double angle_degrees, int* reoriented) {
  const size_t nfaces = mesh->face_vertex_counts.size();
  const size_t ncorners = mesh->face_vertex_indices.size();
  const size_t npoints = mesh->points.size();

  // Weld positions by value.
  std::vector<int> weld(npoints);
  {
    std::unordered_map<std::array<uint32_t, 3>, int, PointKeyHash> seen;
    seen.reserve(npoints);
    for (size_t i = 0; i < npoints; ++i) {
      std::array<float, 3> p = mesh->points[i];
      for (float& c : p)
        if (c == 0.0f) c = 0.0f;  // -0 and 0 are one position
      std::array<uint32_t, 3> key;
      std::memcpy(key.data(), p.data(), sizeof(key));
      const int next = static_cast<int>(seen.size());
      weld[i] = seen.emplace(key, next).first->second;
    }
  }
  size_t nwelded = 0;
  for (int w : weld) nwelded = std::max(nwelded, static_cast<size_t>(w) + 1);

  // Face normals and, per corner, the interior angle.
  std::vector<Vec3> face_normal(nfaces);
  std::vector<char> face_ok(nfaces, 0);
  std::vector<double> corner_angle(ncorners, 0.0);
  std::vector<size_t> start(nfaces + 1, 0);
  int degenerate = 0;
  int flipped = 0;
  for (size_t f = 0; f < nfaces; ++f) {
    const size_t n = static_cast<size_t>(std::max(0, mesh->face_vertex_counts[f]));
    start[f + 1] = start[f] + n;
    auto pt = [&](size_t k) -> const std::array<float, 3>& {
      return mesh->points[mesh->face_vertex_indices[start[f] + k % n]];
    };
    Vec3 sum{0, 0, 0};
    for (size_t k = 0; k < n; ++k) {
      const auto& a = pt(k);
      const auto& b = pt(k + 1);
      sum[0] += (double(a[1]) - b[1]) * (double(a[2]) + b[2]);
      sum[1] += (double(a[2]) - b[2]) * (double(a[0]) + b[0]);
      sum[2] += (double(a[0]) - b[0]) * (double(a[1]) + b[1]);
    }
    const double len = Length(sum);
    if (n >= 3 && std::isfinite(len) && len > 0) {
      face_normal[f] = {sum[0] / len, sum[1] / len, sum[2] / len};
      face_ok[f] = 1;
      // Orient the face by the file's normals at its corners, when it has
      // some: a face wound against its neighbours (or a sliver whose winding
      // rounding decides) would otherwise spoil the corners around it.
      Vec3 reference{0, 0, 0};
      for (size_t k = 0; k < n; ++k) {
        Vec3 v;
        if (FileNormalOf(*mesh, f, start[f] + k, &v))
          for (int i = 0; i < 3; ++i) reference[i] += v[i];
      }
      if (Dot(reference, face_normal[f]) < 0) {
        for (double& x : face_normal[f]) x = -x;
        ++flipped;
      }
      for (size_t k = 0; k < n; ++k) {
        const Vec3 u = Sub(pt(k + n - 1), pt(k)), v = Sub(pt(k + 1), pt(k));
        const double lu = Length(u), lv = Length(v);
        if (lu > 0 && lv > 0)
          corner_angle[start[f] + k] = std::acos(std::clamp(Dot(u, v) / (lu * lv), -1.0, 1.0));
      }
    } else {
      ++degenerate;
    }
  }

  // Faces around each welded position.
  std::vector<std::vector<Incident>> around(nwelded);
  for (size_t f = 0; f < nfaces; ++f) {
    if (!face_ok[f]) continue;
    for (size_t c = start[f]; c < start[f + 1]; ++c)
      around[weld[mesh->face_vertex_indices[c]]].push_back({static_cast<int>(f), corner_angle[c]});
  }

  // A small slack so that faces exactly at the threshold count in spite of
  // rounding (a cube's 90 degrees at 90).
  const double kPi = 3.14159265358979323846;
  const double cos_limit = std::cos(angle_degrees * kPi / 180.0) - 1e-9;

  std::vector<std::array<float, 3>> out(ncorners);
  for (size_t f = 0; f < nfaces; ++f) {
    for (size_t c = start[f]; c < start[f + 1]; ++c) {
      Vec3 n;
      if (!face_ok[f]) {
        n = FileNormal(*mesh, f, c);
      } else {
        const Vec3& own = face_normal[f];
        Vec3 sum{0, 0, 0};
        for (const Incident& in : around[weld[mesh->face_vertex_indices[c]]]) {
          const Vec3& other = face_normal[in.face];
          if (in.face != static_cast<int>(f) && Dot(own, other) < cos_limit) continue;
          for (int i = 0; i < 3; ++i) sum[i] += other[i] * in.weight;
        }
        const double l = Length(sum);
        n = (l > 1e-12 && std::isfinite(l)) ? Vec3{sum[0] / l, sum[1] / l, sum[2] / l} : own;
      }
      out[c] = {static_cast<float>(n[0]), static_cast<float>(n[1]), static_cast<float>(n[2])};
    }
  }

  mesh->file_normals = std::move(mesh->normals);
  mesh->file_normals_per_corner = mesh->normals_per_corner;
  mesh->normals = std::move(out);
  mesh->normals_per_corner = true;
  if (reoriented) *reoriented = flipped;
  return degenerate;
}

}  // namespace usd_scene_import
