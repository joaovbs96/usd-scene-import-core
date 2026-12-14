// Copyright 2025-2026 João Vítor Silva
// SPDX-License-Identifier: Apache-2.0
//
// Reference values for transform, camera, look-at and handedness conversions.

#include <cmath>
#include <vector>

#include "test_support.h"
#include "usd_scene_import/io/math.h"

using namespace usd_scene_import;

namespace {

void NearAll(const Vec3& a, const Vec3& b, double eps = 1e-6) {
  for (int i = 0; i < 3; ++i) CHECK_NEAR(a[i], b[i], eps);
}

void NearMat(const Mat4& a, const Mat4& b, double eps = 1e-6) {
  for (int i = 0; i < 16; ++i) CHECK_NEAR(a[i], b[i], eps);
}

}  // namespace

// Reference values for the order of composed Mitsuba transforms
TEST(MitsubaTransformsApplyLaterOperationsLast) {
  // translate then scale: S * T, so (1,1,1) -> (2,2,2) -> (4,6,8)
  const Mat4 m = Mat4Multiply(ScaleMatrix(2, 2, 2), TranslateMatrix(1, 2, 3));
  NearAll(TransformPoint(m, {1, 1, 1}), {4, 6, 8});
  NearAll(TransformPoint(ScaleMatrix(2, 1, 1), {1, 1, 1}), {2, 1, 1});
  // rotate about +y: right-hand rule, +x goes to -z
  NearAll(TransformPoint(RotateMatrix(90, 0, 1, 0), {1, 0, 0}), {0, 0, -1});
  const Mat4 rz_then_t = Mat4Multiply(TranslateMatrix(0, 0, 1), RotateMatrix(90, 0, 0, 1));
  NearAll(TransformPoint(rz_then_t, {1, 0, 0}), {0, 1, 1});
}

TEST(TransformsComposeAndInvert) {
  const Mat4 t = TranslateMatrix(1, 2, 3);
  const Mat4 s = ScaleMatrix(2, 2, 2);
  NearAll(TransformPoint(Mat4Multiply(t, s), {1, 1, 1}), {3, 4, 5});
  NearAll(TransformPoint(RotateMatrix(90, 0, 0, 1), {1, 0, 0}), {0, 1, 0});
  Mat4 inv;
  CHECK(Mat4Invert(Mat4Multiply(t, s), &inv));
  NearAll(TransformPoint(Mat4Multiply(Mat4Multiply(t, s), inv), {7, 8, 9}), {7, 8, 9});
  Mat4 ignored;
  CHECK(!Mat4Invert(ScaleMatrix(1, 0, 1), &ignored));
}

TEST(RotateAxisIsNormalised) {
  NearMat(RotateMatrix(90, 0, 0, 5), RotateMatrix(90, 0, 0, 1));
  // A zero axis falls back to +z instead of producing NaNs.
  NearMat(RotateMatrix(90, 0, 0, 0), RotateMatrix(90, 0, 0, 1));
}

// Reference values for Mitsuba look-at matrices
TEST(MitsubaLookAtColumnsAreLeftUpDirOrigin) {
  Mat4 m;
  const Vec3 up{0, 1, 0};
  CHECK(MitsubaLookAt({1, 2, 3}, {1, 2, 4}, &up, &m));
  NearMat(m, {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 1, 2, 3, 1});
  Mat4 t;
  CHECK(MitsubaLookAt({0, 0, 5}, {0, 0, 0}, &up, &t));
  NearAll(TransformPoint(t, {0, 0, 1}), {0, 0, 4});
  NearAll(TransformPoint(t, {1, 0, 0}), {-1, 0, 5});  // camera +x (image left) is world -x
  CHECK(!MitsubaLookAt({1, 1, 1}, {1, 1, 1}, &up, &t));
}

TEST(MitsubaLookAtPicksAnUpWhenNoneIsGiven) {
  Mat4 m;
  CHECK(MitsubaLookAt({0, 0, 0}, {0, 0, 1}, nullptr, &m));
  CHECK_NEAR(Mat3Determinant(m), 1, 1e-9);
  const Vec3 parallel{0, 0, 3};
  Mat4 p;
  CHECK(MitsubaLookAt({0, 0, 0}, {0, 0, 1}, &parallel, &p));
  CHECK_NEAR(Mat3Determinant(p), 1, 1e-9);
}

// Reference values for Mitsuba camera handedness
TEST(MitsubaCameraSeesTheImageUnmirrored) {
  const Vec3 up{0, 1, 0};
  Mat4 to_world;
  CHECK(MitsubaLookAt({1, 2, -5}, {0, 0.5, 0}, &up, &to_world));
  const Mat4 cam = MitsubaCameraToUsd(to_world);
  CHECK_NEAR(Mat3Determinant(cam), 1, 1e-9);
  Mat4 view, local;
  CHECK(Mat4Invert(cam, &view));
  CHECK(Mat4Invert(to_world, &local));
  const std::vector<Vec3> points = {{0.3, 0.1, 0.2}, {-0.4, 0.9, 0.5}, {0.0, -0.2, -0.6}};
  for (const Vec3& p : points) {
    const Vec3 q = TransformPoint(local, p);  // Mitsuba camera space: +z forward, +x image left
    const Vec3 v = TransformPoint(view, p);   // USD: -z forward, +x image right
    CHECK_NEAR(v[0] / -v[2], -q[0] / q[2], 1e-6);
    CHECK_NEAR(v[1] / -v[2], q[1] / q[2], 1e-6);
  }
}

// Reference values for the pbrt look-at conversion
TEST(PbrtLookAtMapsEyeToOriginAndTargetToPlusZ) {
  Mat4 m;
  CHECK(PbrtLookAt({0, 0, -5}, {0, 0, 0}, {0, 1, 0}, &m));
  NearAll(TransformPoint(m, {0, 0, -5}), {0, 0, 0});
  NearAll(TransformPoint(m, {0, 0, 0}), {0, 0, 5});
  NearAll(TransformPoint(m, {1, 0, -5}), {1, 0, 0});
  CHECK(Mat3Determinant(m) > 0);
  CHECK(!PbrtLookAt({0, 0, 0}, {0, 1, 0}, {0, 1, 0}, &m));
}

// Reference values for pbrt camera handedness
TEST(PbrtProperCameraMirrorsZOnce) {
  Mat4 cam;
  CHECK(PbrtLookAt({0, 0, -5}, {0, 0, 0}, {0, 1, 0}, &cam));
  const Handedness h = PbrtHandedness(cam);
  CHECK(h.mirror);
  BakedMesh baked;
  CHECK(BakeMeshTransform({{0, 0, 1}, {1, 0, 1}, {0, 1, 1}}, {{0, 0, 1}, {0, 0, 1}, {0, 0, 1}},
                          {0, 1, 2}, h.matrix, false, &baked));
  NearAll(baked.positions[0], {0, 0, -1});
  NearAll(baked.positions[2], {0, 1, -1});
  NearAll(baked.normals[1], {0, 0, -1});
  CHECK(baked.flipped);
  CHECK_EQ(baked.indices[1], 2);
  CHECK_EQ(baked.indices[2], 1);
  // A camera transform that already flips needs no mirror.
  CHECK(!PbrtHandedness(Mat4Multiply(ScaleMatrix(1, 1, -1), cam)).mirror);
}

// Reference values for converted pbrt cameras
TEST(PbrtConvertedCameraSeesTheSameImageAsPbrt) {
  Mat4 base;
  CHECK(PbrtLookAt({1, 2, -5}, {0, 0.5, 0}, {0, 1, 0}, &base));
  const Mat4 cams[] = {base, Mat4Multiply(ScaleMatrix(1, 1, -1), base)};
  const std::vector<Vec3> points = {{0.3, 0.1, 0.2}, {-0.4, 0.9, 0.5}, {0.0, -0.2, -0.6}};
  for (const Mat4& camera_from_world : cams) {
    const Handedness h = PbrtHandedness(camera_from_world);
    Mat4 cam_to_world, view;
    CHECK(PbrtCameraToUsd(camera_from_world, h.matrix, &cam_to_world));
    CHECK_NEAR(Mat3Determinant(cam_to_world), 1, 1e-9);
    CHECK(Mat4Invert(cam_to_world, &view));
    for (const Vec3& p : points) {
      const Vec3 q = TransformPoint(camera_from_world, p);  // pbrt camera space, +z forward
      const Vec3 v = TransformPoint(view, TransformPoint(h.matrix, p));  // USD, -z forward
      CHECK_NEAR(v[0] / -v[2], q[0] / q[2], 1e-6);
      CHECK_NEAR(v[1] / -v[2], q[1] / q[2], 1e-6);
    }
  }
}

// Reference values for orthographic lens sizes
TEST(OrthographicLensIsTenTimesTheWindowInSceneUnits) {
  const CameraLens lens = OrthographicLens(4, 3);
  CHECK_NEAR(lens.horizontal_aperture, 40, 1e-12);
  CHECK_NEAR(lens.vertical_aperture, 30, 1e-12);
  const CameraLens fallback = OrthographicLens(-1, 0);
  CHECK_NEAR(fallback.horizontal_aperture, 20, 1e-12);
  CHECK_NEAR(fallback.vertical_aperture, 20, 1e-12);
}

TEST(FovAxisSelectsTheSpannedImageAxis) {
  // x: 36 mm wide aperture, f = 18 / tan(45 deg) = 18
  CHECK_NEAR(LensForFov(90, 800.0 / 1000, FovAxis::kX).focal_length, 18, 1e-9);
  CHECK_NEAR(LensForFov(90, 16.0 / 9, FovAxis::kX).focal_length, 18, 1e-9);
  // y: half height 22.5 (portrait) or 10.125 (landscape)
  CHECK_NEAR(LensForFov(90, 800.0 / 1000, FovAxis::kY).focal_length, 22.5, 1e-9);
  CHECK_NEAR(LensForFov(90, 16.0 / 9, FovAxis::kY).focal_length, 10.125, 1e-9);
  CHECK_NEAR(LensForFov(90, 800.0 / 1000, FovAxis::kSmaller).focal_length, 18, 1e-9);
  CHECK_NEAR(LensForFov(90, 800.0 / 1000, FovAxis::kLarger).focal_length, 22.5, 1e-9);
  CHECK_NEAR(LensForFov(90, 16.0 / 9, FovAxis::kSmaller).focal_length, 10.125, 1e-9);
  CHECK_NEAR(LensForFov(90, 16.0 / 9, FovAxis::kLarger).focal_length, 18, 1e-9);
  CHECK_NEAR(LensForFov(90, 800.0 / 1000, FovAxis::kDiagonal).focal_length,
             std::hypot(36.0, 45.0) / 2, 1e-9);
}

TEST(AFovOfHalfATurnOrMoreFallsBackToNinetyDegrees) {
  CHECK_NEAR(LensForFov(180, 16.0 / 9, FovAxis::kX).focal_length, 18, 1e-9);
  CHECK_NEAR(LensForFov(270, 16.0 / 9, FovAxis::kX).focal_length, 18, 1e-9);
}

// Reference values for the axis a pbrt field of view spans
TEST(PbrtFovSpansTheShorterAxis) {
  const CameraLens portrait = LensForFov(90, 800.0 / 1000, FovAxis::kSmaller);
  CHECK_NEAR(portrait.horizontal_aperture, 36, 1e-9);
  CHECK_NEAR(portrait.vertical_aperture, 45, 1e-9);
  CHECK_NEAR(portrait.focal_length, 18, 1e-9);
  const CameraLens landscape = LensForFov(90, 16.0 / 9, FovAxis::kSmaller);
  CHECK_NEAR(landscape.vertical_aperture, 20.25, 1e-9);
  CHECK_NEAR(landscape.focal_length, 10.125, 1e-9);
}

TEST(FovFallsBackOnInvalidInput) {
  const CameraLens lens = LensForFov(-3, 0, FovAxis::kX);
  CHECK_NEAR(lens.focal_length, 18, 1e-9);
  CHECK_NEAR(lens.vertical_aperture, 36.0 / (1280.0 / 720.0), 1e-9);
}

TEST(FovFromFocalLengthOnTheDiagonal) {
  CHECK_NEAR(FovFromFocalLength35mm(50), 2 * std::atan(std::hypot(36.0, 24.0) / 100) * 180 / kPi,
             1e-9);
  CHECK_NEAR(FovFromFocalLength35mm(0), FovFromFocalLength35mm(50), 1e-12);
}

TEST(BakeReverseOrientationFlipsNormalsAndWinding) {
  BakedMesh baked;
  CHECK(BakeMeshTransform({{0, 0, 0}, {1, 0, 0}, {0, 1, 0}}, {{0, 0, 1}, {0, 0, 1}, {0, 0, 1}},
                          {0, 1, 2}, Mat4Identity(), true, &baked));
  CHECK(baked.flipped);
  NearAll(baked.normals[0], {0, 0, -1});
  Mat4 singular = ScaleMatrix(1, 1, 0);
  CHECK(!BakeMeshTransform({{0, 0, 0}}, {}, {}, singular, false, &baked));
}

TEST(UpAxisConversionTurnsUpIntoUp) {
  Mat4 m;
  CHECK(UpAxisConversion('Z', 'Y', 1, &m));
  NearAll(TransformDirection(m, {0, 0, 1}), {0, 1, 0});
  CHECK(UpAxisConversion('Y', 'Z', 0.5, &m));
  NearAll(TransformDirection(m, {0, 1, 0}), {0, 0, 0.5});
  CHECK(UpAxisConversion('Y', 'Y', 1, &m));
  NearMat(m, Mat4Identity());
  CHECK(!UpAxisConversion('X', 'Y', 1, &m));
  CHECK(!UpAxisConversion('Y', 'Y', 0, &m));
}

TEST(LightFrameKeepsTranslationAndRotationOnly) {
  // Scale and shear are dropped; the axes stay unit length and orthogonal.
  const Mat4 m = Mat4Multiply(TranslateMatrix(1, 2, 3),
                              Mat4Multiply(RotateMatrix(90, 0, 1, 0), ScaleMatrix(2, 3, 4)));
  bool mirrored = true;
  const Mat4 f = LightFrame(m, false, &mirrored);
  CHECK(!mirrored);
  CHECK_NEAR(f[12], 1, 1e-12);
  CHECK_NEAR(f[13], 2, 1e-12);
  CHECK_NEAR(f[14], 3, 1e-12);
  CHECK_NEAR(Mat3Determinant(f), 1.0, 1e-9);
  // Rotating 90 degrees about y sends +z to +x.
  CHECK_NEAR(f[8], 1, 1e-9);
  CHECK_NEAR(f[10], 0, 1e-9);
}

TEST(LightFrameFlipPointsAUsdLightAlongThePlusZOfTheSource) {
  // A USD light shines along its local -Z. With the flip, local -Z is the
  // source's +Z, whatever the rotation.
  const Mat4 m = RotateMatrix(30, 1, 1, 0);
  const Mat4 f = LightFrame(m, true);
  const Vec3 shine = TransformDirection(f, {0, 0, -1});
  const Vec3 want = TransformDirection(m, {0, 0, 1});
  for (size_t i = 0; i < 3; ++i) CHECK_NEAR(shine[i], want[i], 1e-9);
  CHECK_NEAR(Mat3Determinant(f), 1.0, 1e-9);
}

TEST(LightFrameUndoesAMirror) {
  bool mirrored = false;
  const Mat4 f = LightFrame(ScaleMatrix(-1, 1, 1), false, &mirrored);
  CHECK(mirrored);
  CHECK_NEAR(Mat3Determinant(f), 1.0, 1e-9);
  // The shining axis (z) is kept.
  CHECK_NEAR(f[10], 1, 1e-9);
}

int main() { return RUN_ALL_TESTS(); }
