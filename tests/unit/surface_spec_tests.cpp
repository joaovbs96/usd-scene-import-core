// Copyright 2025-2026 João Vítor Silva
// SPDX-License-Identifier: Apache-2.0
//
// The surface description and the 2D texture coordinate maps (no OpenUSD).

#include <cmath>
#include <string>
#include <vector>

#include "test_support.h"
#include "usd_scene_import/io/math.h"
#include "usd_scene_import/io/affine2.h"
#include "usd_scene_import/io/surface_spec.h"

using namespace usd_scene_import;
namespace {
void Apply(const Affine2& m, double u, double v, double* ou, double* ov) {
  *ou = m.a * u + m.c * v + m.e;
  *ov = m.b * u + m.d * v + m.f;
}
}  // namespace

TEST(TaggedColoursConvertToLinearRec709) {
  Vec3 out{};
  CHECK(ColorToLinearRec709({0.1, 0.2, 0.3}, "", &out));
  CHECK_NEAR(out[1], 0.2, 0);
  // White stays white in every space (all share the D65 white after adaptation).
  for (const char* space : {kColorSpaceLinearRec709, kColorSpaceLinearRec2020,
                            kColorSpaceLinearP3D65, kColorSpaceAcesAp0}) {
    CHECK(ColorToLinearRec709({1, 1, 1}, space, &out));
    for (double c : out) CHECK_NEAR(c, 1, 1e-9);
  }
  // Rec. 2020 green is outside Rec. 709: a negative red.
  CHECK(ColorToLinearRec709({0, 1, 0}, kColorSpaceLinearRec2020, &out));
  CHECK_NEAR(out[0], -0.5876411388, 1e-9);
  CHECK(!ColorToLinearRec709({1, 1, 1}, "acescg_typo", &out));
}

TEST(AffineComposeAppliesTheInnerMapFirst) {
  Affine2 scale, shift;
  scale.a = 2;
  scale.d = 3;
  shift.e = 1;
  shift.f = 1;
  double u, v;
  Apply(Compose(scale, shift), 0.5, 0.5, &u, &v);  // (0.5 + 1) * 2, (0.5 + 1) * 3
  CHECK_NEAR(u, 3.0, 1e-12);
  CHECK_NEAR(v, 4.5, 1e-12);
  Apply(Compose(shift, scale), 0.5, 0.5, &u, &v);  // 0.5 * 2 + 1, 0.5 * 3 + 1
  CHECK_NEAR(u, 2.0, 1e-12);
  CHECK_NEAR(v, 2.5, 1e-12);
  CHECK(IsIdentity(Compose(Affine2(), Affine2())));
}

TEST(FlipVIsItsOwnInverseAndKeepsU) {
  double u, v;
  Apply(FlipV(), 0.25, 0.1, &u, &v);
  CHECK_NEAR(u, 0.25, 1e-12);
  CHECK_NEAR(v, 0.9, 1e-12);
  CHECK(IsIdentity(Compose(FlipV(), FlipV())));
}

TEST(AffineFromMat4TakesRowsAndColumnsZeroOneAndThree) {
  Mat4 m = Mat4Multiply(TranslateMatrix(0.5, 0.25, 7), ScaleMatrix(4, 5, 6));
  const Affine2 a = AffineFromMat4(m);
  double u, v;
  Apply(a, 1, 1, &u, &v);  // 4 + 0.5, 5 + 0.25
  CHECK_NEAR(u, 4.5, 1e-12);
  CHECK_NEAR(v, 5.25, 1e-12);
}

TEST(ScaleOffsetScalesFirstThenShifts) {
  double u, v;
  Apply(ScaleOffset(4, 2, 0.5, 0.25), 1, 1, &u, &v);
  CHECK_NEAR(u, 4.5, 1e-12);
  CHECK_NEAR(v, 2.25, 1e-12);
  CHECK(IsIdentity(ScaleOffset(1, 1, 0, 0)));
}

TEST(SettingAnInputAgainReplacesIt) {
  SurfaceSpec spec;
  spec.SetFloat("coat_weight", 1);
  spec.SetFloat("coat_weight", 0.5);
  CHECK_EQ(spec.inputs.size(), size_t(1));
  CHECK_NEAR(spec.Find("coat_weight")->value.constant[0], 0.5, 1e-12);
  CHECK(spec.Find("missing") == nullptr);
}

TEST(NodeTypesFollowTheirOperandsAndImageChannels) {
  ImageSource image;
  image.file = "a.png";
  CHECK(ImageTexture(image, ImageChannels::kColor)->type == ValueType::kColor);
  CHECK(ImageTexture(image, ImageChannels::kFloat)->type == ValueType::kFloat);
  CHECK(ImageTexture(image, ImageChannels::kLuminance)->type == ValueType::kFloat);
  CHECK(ImageTexture(image, ImageChannels::kVector3)->type == ValueType::kVector3);
  TexturePtr color = ConstantColor({1, 0, 0});
  CHECK(BinaryTexture(TextureNode::Op::kMultiply, color, ConstantFloat(2))->type ==
        ValueType::kColor);
  CHECK(MixTexture(ConstantFloat(0), ConstantFloat(1), ConstantFloat(0.5))->type ==
        ValueType::kFloat);
  CHECK(BumpTexture(ConstantFloat(0), 1)->type == ValueType::kVector3);
}

TEST(TextureFilesAreListedInOrderWithoutDuplicates) {
  ImageSource a, b;
  a.file = "a.png";
  b.file = "b.png";
  SurfaceSpec spec;
  spec.SetTexture("base_color", SurfaceInput::Type::kColor, ImageTexture(a, ImageChannels::kColor));
  spec.SetTexture("specular_roughness", SurfaceInput::Type::kFloat,
                  ImageTexture(b, ImageChannels::kFloat));
  spec.SetTexture("coat_weight", SurfaceInput::Type::kFloat, ImageTexture(a, ImageChannels::kFloat));
  spec.SetTexture("geometry_normal", SurfaceInput::Type::kVector3,
                  NormalMapTexture(ImageTexture(b, ImageChannels::kVector3), 1));
  const std::vector<std::string> files = SurfaceTextureFiles(spec);
  CHECK_EQ(files.size(), size_t(2));
  CHECK_EQ(files[0], std::string("a.png"));
  CHECK_EQ(files[1], std::string("b.png"));
}

TEST(InputsRankInTheShadersParameterOrder) {
  CHECK(OpenPbrInputRank("base_weight") < OpenPbrInputRank("base_color"));
  CHECK(OpenPbrInputRank("base_color") < OpenPbrInputRank("specular_roughness"));
  CHECK(OpenPbrInputRank("fuzz_color") < OpenPbrInputRank("fuzz_roughness"));
  CHECK(OpenPbrInputRank("emission_color") < OpenPbrInputRank("geometry_opacity"));
  CHECK(OpenPbrInputRank("geometry_normal") < OpenPbrInputRank("not_an_input"));
  CHECK(OpenPbrInputRank("geometry_tangent") < OpenPbrInputRank("geometry_coat_tangent"));
  CHECK(OpenPbrInputRank("geometry_coat_tangent") < OpenPbrInputRank("not_an_input"));
  CHECK_EQ(OpenPbrInputRank("not_an_input"), OpenPbrInputRank("another_unknown"));
}

TEST(ThinWalledSubsurfaceFollowsTheSpecification) {
  // R = 0.5 S (1 - g), T = 0.5 S (1 + g): S = R + T, linear in the albedos.
  const ThinWalledSubsurface a = ThinWalledSubsurfaceFromAlbedos({0.2, 0.3, 0.1}, {0.2, 0.1, 0.3});
  CHECK_NEAR(a.color[0], 0.4, 1e-12);
  CHECK_NEAR(a.color[1], 0.4, 1e-12);
  CHECK_NEAR(a.anisotropy, 0, 1e-12);
  const ThinWalledSubsurface b = ThinWalledSubsurfaceFromAlbedos({0.1, 0.1, 0.1}, {0.3, 0.3, 0.3});
  CHECK_NEAR(b.color[2], 0.4, 1e-12);
  CHECK_NEAR(b.anisotropy, 0.5, 1e-12);
  CHECK_NEAR(0.5 * b.color[0] * (1 - b.anisotropy), 0.1, 1e-12);  // reflected
  CHECK_NEAR(0.5 * b.color[0] * (1 + b.anisotropy), 0.3, 1e-12);  // transmitted
  // Clamped to an energy-conserving sheet; black is isotropic.
  CHECK_NEAR(ThinWalledSubsurfaceFromAlbedos({0.8, 0, 0}, {0.7, 0, 0}).color[0], 1, 0);
  CHECK_NEAR(ThinWalledSubsurfaceFromAlbedos({0, 0, 0}, {0, 0, 0}).anisotropy, 0, 0);
}

int main() { return RUN_ALL_TESTS(); }
