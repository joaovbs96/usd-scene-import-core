// Copyright 2025-2026 João Vítor Silva
// SPDX-License-Identifier: Apache-2.0
//
// Plain 4x4 matrix, camera and handedness maths for scene description
// formats. No OpenUSD here (usd/convert.h converts to Gf).
//
// A Mat4 is 16 doubles, column-major: element (row r, column c) is m[c * 4 + r]
// and the translation is m[12..14]. For column vectors p' = M * p. The same 16
// numbers are a GfMatrix4d in OpenUSD's row-vector convention (p' = p * M).

#ifndef USD_SCENE_IMPORT_IO_MATH_H
#define USD_SCENE_IMPORT_IO_MATH_H

#include <array>
#include <vector>

namespace usd_scene_import {

using Mat4 = std::array<double, 16>;
using Vec3 = std::array<double, 3>;

constexpr double kPi = 3.14159265358979323846;

Mat4 Mat4Identity();
// a * b: b is applied first.
Mat4 Mat4Multiply(const Mat4& a, const Mat4& b);
// False when the matrix is singular (`out` is left alone).
bool Mat4Invert(const Mat4& m, Mat4* out);
// Determinant of the upper-left 3x3; a negative sign means the transform
// swaps handedness.
double Mat3Determinant(const Mat4& m);

Mat4 TranslateMatrix(double x, double y, double z);
Mat4 ScaleMatrix(double x, double y, double z);
// Rotation by `degrees` about an axis (any length; right-hand rule, which
// pbrt and Mitsuba agree on).
Mat4 RotateMatrix(double degrees, double ax, double ay, double az);

Vec3 TransformPoint(const Mat4& m, const Vec3& p);
Vec3 TransformDirection(const Mat4& m, const Vec3& d);

// Mitsuba's look_at: columns (left, up, direction, origin) with
// left = up x direction. Without a usable `up` an orthogonal one is picked.
// False when origin and target coincide.
bool MitsubaLookAt(const Vec3& origin, const Vec3& target, const Vec3* up, Mat4* out);
// pbrt's LookAt: cameraFromWorld, the inverse of the frame (right, up,
// direction, eye). False for a degenerate vector.
bool PbrtLookAt(const Vec3& eye, const Vec3& look, const Vec3& up, Mat4* cameraFromWorld);

// How a transform swaps handedness: a pbrt scene whose camera frame is proper
// (positive determinant) is left-handed and gets Z mirrored once.
struct Handedness {
  bool mirror = false;
  Mat4 matrix = Mat4Identity();  // scale(1, 1, -1) when mirrored
};
Handedness PbrtHandedness(const Mat4& cameraFromWorld);

// Camera-to-world matrices for a USD camera, which looks down -Z with +Y up.
// Mitsuba cameras look down +Z with +X to the image left: flip X and Z, keep the
// rotation only (scale is dropped; a mirroring to_world keeps its view).
Mat4 MitsubaCameraToUsd(const Mat4& toWorld);
// pbrt cameras look down +Z: worldMirror * worldFromCamera * flipZ.
bool PbrtCameraToUsd(const Mat4& cameraFromWorld, const Mat4& worldMirror, Mat4* out);

// The frame of a light placed by `to_world`: translation and rotation only
// (scale and shear dropped, a mirror undone on x). With `flip_axis` the frame
// is turned half a turn about x, so a renderer whose lights shine along
// local +Z gets a USD light (which shines along -Z) that points the same
// way. `mirrored` reports a mirror in `to_world`.
Mat4 LightFrame(const Mat4& to_world, bool flip_axis, bool* mirrored = nullptr);

// The image axis a field of view spans.
enum class FovAxis { kX, kY, kDiagonal, kSmaller, kLarger };

// USD lens: 36 mm wide aperture, height from the aspect, and the focal length
// whose field of view spans `axis`. A fov outside (0, 180) degrees falls back
// to 90 degrees, an invalid aspect to 16:9.
struct CameraLens {
  double horizontal_aperture = 36;
  double vertical_aperture = 20.25;
  double focal_length = 18;
};
CameraLens LensForFov(double fov_degrees, double aspect, FovAxis axis);

// The lens of an orthographic USD camera that sees a `width` x `height`
// window (scene units) centred on its axis. USD gives an orthographic
// camera's apertures in tenths of a scene unit, so each aperture is ten times
// the window size; the focal length does not change the view and is left at
// 50. Values that are not positive and finite give a 2 x 2 window.
CameraLens OrthographicLens(double width, double height);

// The field of view, in degrees, of a 35 mm equivalent focal length measured
// on the film diagonal (36 x 24 mm). A focal length of 0 or less means 50 mm.
double FovFromFocalLength35mm(double focal_length_mm);

// A mesh transform baked into positions, normals and winding. The winding
// flips when the transform (with `reverse_orientation`) swaps handedness, so
// the facing stays consistent with the transformed normals.
struct BakedMesh {
  std::vector<Vec3> positions;
  std::vector<Vec3> normals;  // empty when the input had none
  std::vector<int> indices;   // triangles
  bool flipped = false;
};
// False when the matrix is singular.
bool BakeMeshTransform(const std::vector<Vec3>& positions, const std::vector<Vec3>& normals,
                       const std::vector<int>& indices, const Mat4& matrix,
                       bool reverse_orientation, BakedMesh* out);

// The rotation that turns a scene whose up axis is `from` ('Y' or 'Z') into one
// whose up axis is `to`, times `scale` (for a change of units). False for any
// other axis or a scale that is not positive.
bool UpAxisConversion(char from, char to, double scale, Mat4* out);

}  // namespace usd_scene_import

#endif  // USD_SCENE_IMPORT_IO_MATH_H
