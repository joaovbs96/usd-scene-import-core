// Copyright 2025-2026 João Vítor Silva
// SPDX-License-Identifier: Apache-2.0

#include "usd_scene_import/io/conductor.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <string>

namespace usd_scene_import {

namespace {

struct NamedMetal {
  const char* name;
  Vec3 eta;
  Vec3 k;
};

// Derived data: the RGB complex indices of refraction of measured metal and
// dielectric spectra, integrated to linear sRGB. The values are copied from
// ComplexIorData.hpp of the Tungsten renderer (zlib licence, Benedikt
// Bitterli); see the NOTICE file. A few k values are slightly negative in
// the source, a fit artefact; they are clamped to zero when used. The CuZn
// row is not in that file: it integrates the CIE 1931 weighted spectrum of
// pbrt-v4's metal-CuZn-eta and metal-CuZn-k the same way.
const NamedMetal kMetals[] = {
    {"a-C", {{2.9440999183, 2.2271502925, 1.9681668794}}, {{0.8874329109, 0.7993216383, 0.8152862927}}},
    {"Ag", {{0.1552646489, 0.1167232965, 0.1383806959}}, {{4.8283433224, 3.1222459278, 2.1469504455}}},
    {"Al", {{1.6574599595, 0.8803689579, 0.5212287346}}, {{9.2238691996, 6.2695232477, 4.8370012281}}},
    {"AlAs", {{3.6051023902, 3.2329365777, 2.2175611545}}, {{0.0006670247, -0.0004999400, 0.0074261204}}},
    {"AlSb", {{-0.0485225705, 4.1427547893, 4.6697691348}}, {{-0.0363741915, 0.0937665154, 1.3007390124}}},
    {"Au", {{0.1431189557, 0.3749570432, 1.4424785571}}, {{3.9831604247, 2.3857207478, 1.6032152899}}},
    {"Be", {{4.1850592788, 3.1850604423, 2.7840913457}}, {{3.8354398268, 3.0101260162, 2.8690088743}}},
    {"Cr", {{4.3696828663, 2.9167024892, 1.6547005413}}, {{5.2064337956, 4.2313645277, 3.7549467933}}},
    {"CsI", {{2.1449030413, 1.7023164587, 1.6624194173}}, {{0.0000000000, 0.0000000000, 0.0000000000}}},
    {"Cu", {{0.2004376970, 0.9240334304, 1.1022119527}}, {{3.9129485033, 2.4528477015, 2.1421879552}}},
    {"CuZn", {{0.5197690597, 0.4885060235, 1.0420098075}}, {{4.3305825766, 2.5481059654, 1.5918905964}}},
    {"Cu2O", {{3.5492833755, 2.9520622449, 2.7369202137}}, {{0.1132179294, 0.1946659670, 0.6001681264}}},
    {"CuO", {{3.2453822204, 2.4496293965, 2.1974114493}}, {{0.5202739621, 0.5707372756, 0.7172250613}}},
    {"d-C", {{2.7112524747, 2.3185812849, 2.2288565009}}, {{0.0000000000, 0.0000000000, 0.0000000000}}},
    {"Hg", {{2.3989314904, 1.4400254917, 0.9095512090}}, {{6.3276269444, 4.3719414152, 3.4217899270}}},
    {"HgTe", {{4.7795267752, 3.2309984581, 2.6600252401}}, {{1.6319827058, 1.5808189339, 1.7295753852}}},
    {"Ir", {{3.0864098394, 2.0821938440, 1.6178866805}}, {{5.5921510077, 4.0671757150, 3.2672611269}}},
    {"K", {{0.0640493070, 0.0464100621, 0.0381842017}}, {{2.1042155920, 1.3489364357, 0.9132113889}}},
    {"Li", {{0.2657871942, 0.1956102432, 0.2209198538}}, {{3.5401743407, 2.3111306542, 1.6685930000}}},
    {"MgO", {{2.0895885542, 1.6507224525, 1.5948759692}}, {{0.0000000000, -0.0000000000, 0.0000000000}}},
    {"Mo", {{4.4837010280, 3.5254578255, 2.7760769438}}, {{4.1111307988, 3.4208716252, 3.1506031404}}},
    {"Na", {{0.0602665320, 0.0561412435, 0.0619909494}}, {{3.1792906496, 2.1124800781, 1.5790940266}}},
    {"Nb", {{3.4201353595, 2.7901921379, 2.3955856658}}, {{3.4413817900, 2.7376437930, 2.5799132708}}},
    {"Ni", {{2.3672753521, 1.6633583302, 1.4670554172}}, {{4.4988329911, 3.0501643957, 2.3454274399}}},
    {"Rh", {{2.5857954933, 1.8601866068, 1.5544279524}}, {{6.7822927110, 4.7029501026, 3.9760892461}}},
    {"Se-e", {{5.7242724833, 4.1653992967, 4.0816099264}}, {{0.8713747439, 1.1052845009, 1.5647788766}}},
    {"Se", {{4.0592611085, 2.8426947380, 2.8207582835}}, {{0.7543791750, 0.6385150558, 0.5215872029}}},
    {"SiC", {{3.1723450205, 2.5259677964, 2.4793623897}}, {{0.0000007284, -0.0000006859, 0.0000100150}}},
    {"SnTe", {{4.5251865890, 1.9811525984, 1.2816819226}}, {{0.0000000000, 0.0000000000, 0.0000000000}}},
    {"Ta", {{2.0625846607, 2.3930915569, 2.6280684948}}, {{2.4080467973, 1.7413705864, 1.9470377016}}},
    {"Te-e", {{7.5090397678, 4.2964603080, 2.3698732430}}, {{5.5842076830, 4.9476231084, 3.9975145063}}},
    {"Te", {{7.3908396088, 4.4821028985, 2.6370708478}}, {{3.2561412892, 3.5273908133, 3.2921683116}}},
    {"ThF4", {{1.8307187117, 1.4422274283, 1.3876488528}}, {{0.0000000000, 0.0000000000, 0.0000000000}}},
    {"TiC", {{3.7004673762, 2.8374356509, 2.5823030278}}, {{3.2656905818, 2.3515586388, 2.1727857800}}},
    {"TiN", {{1.6484691607, 1.1504482522, 1.3797795097}}, {{3.3684596226, 1.9434888540, 1.1020123347}}},
    {"TiO2-e", {{3.1065574823, 2.5131551146, 2.5823844157}}, {{0.0000289537, -0.0000251484, 0.0001775555}}},
    {"TiO2", {{3.4566203131, 2.8017076558, 2.9051485020}}, {{0.0001026662, -0.0000897534, 0.0006356902}}},
    {"VC", {{3.6575665991, 2.7527298065, 2.5326814570}}, {{3.0683516659, 2.1986687713, 1.9631816252}}},
    {"VN", {{2.8656011588, 2.1191817791, 1.9400767149}}, {{3.0323264950, 2.0561075580, 1.6162930914}}},
    {"V", {{4.2775126218, 3.5131538236, 2.7611257461}}, {{3.4911844504, 2.8893580874, 3.1116965117}}},
    {"W", {{4.3707029924, 3.3002972445, 2.9982666528}}, {{3.5006778591, 2.6048652781, 2.2731930614}}},
};

}  // namespace

Vec3 ConductorF0(const ComplexIor& ior) {
  Vec3 f0{};
  for (int i = 0; i < 3; ++i) {
    const double n = ior.eta[i], k = ior.k[i];
    const double den = (n + 1) * (n + 1) + k * k;
    f0[i] = den > 0 ? ((n - 1) * (n - 1) + k * k) / den : 0;
  }
  return f0;
}

double ConductorFresnel(double cos_i, double eta, double k) {
  using C = std::complex<double>;
  cos_i = std::clamp(cos_i, 0.0, 1.0);
  const C n(eta, k);
  const double sin2 = std::max(0.0, 1.0 - cos_i * cos_i);
  const C cos_t = std::sqrt(C(1.0, 0.0) - C(sin2, 0.0) / (n * n));
  const C n_cos_i = n * cos_i;
  const C n_cos_t = n * cos_t;
  const C r_par = (n_cos_i - cos_t) / (n_cos_i + cos_t);
  const C r_perp = (C(cos_i, 0.0) - n_cos_t) / (C(cos_i, 0.0) + n_cos_t);
  return (std::norm(r_par) + std::norm(r_perp)) / 2.0;
}

Vec3 ConductorF82Tint(const ComplexIor& ior) {
  const Vec3 f0 = ConductorF0(ior);
  const double mu = 1.0 / 7.0;
  Vec3 tint{};
  for (int i = 0; i < 3; ++i) {
    const double schlick = f0[i] + (1.0 - f0[i]) * std::pow(1.0 - mu, 5.0);
    const double exact = ConductorFresnel(mu, ior.eta[i], std::max(0.0, ior.k[i]));
    tint[i] = std::clamp(schlick > 0 ? exact / schlick : 1.0, 0.0, 1.0);
  }
  return tint;
}

double ConductorAlbedo(double eta, double k) {
  // Simpson's rule over mu; the step resolves the steep part near a critical
  // angle when k is small.
  const int n = 2048;
  double sum = 0;
  for (int i = 0; i <= n; ++i) {
    const double mu = static_cast<double>(i) / n;
    const double w = (i == 0 || i == n) ? 1 : (i % 2 ? 4 : 2);
    sum += w * ConductorFresnel(std::max(mu, 1e-9), eta, std::max(0.0, k)) * mu;
  }
  return 2 * sum / (3.0 * n);
}

double SchlickF0ForAlbedo(double albedo, double lower) {
  return std::clamp((21.0 * albedo - 1.0) / 20.0, std::clamp(lower, 0.0, 1.0), 1.0);
}

ConductorInputs ConductorOpenPbrInputs(const ComplexIor& ior, const Vec3& scale) {
  ConductorInputs out;
  const Vec3 f0 = ConductorF0(ior);
  const double weight = (scale[0] + scale[1] + scale[2]) / 3.0;
  if (!(weight > 0)) {
    out.base_color = f0;
    out.specular_weight = 0;
    return out;
  }
  const double mu = 1.0 / 7.0;
  for (int i = 0; i < 3; ++i) {
    const double f0_i = std::min(1.0, f0[i] * scale[i] / weight);
    const double schlick = f0_i + (1.0 - f0_i) * std::pow(1.0 - mu, 5.0);
    const double exact = ConductorFresnel(mu, ior.eta[i], std::max(0.0, ior.k[i]));
    out.base_color[i] = f0_i;
    const double tint = schlick > 0 ? scale[i] * exact / (weight * schlick) : 1.0;
    out.specular_color[i] = std::clamp(tint, 0.0, 1.0);
    if (tint > 1) {
      const double albedo = ConductorAlbedo(ior.eta[i], ior.k[i]) * scale[i] / weight;
      out.base_color[i] = SchlickF0ForAlbedo(albedo, f0_i);
    }
  }
  out.specular_weight = weight;
  return out;
}

Vec3 ExtinctionFromReflectance(const Vec3& reflectance) {
  Vec3 k{};
  for (int i = 0; i < 3; ++i) {
    const double r = std::clamp(reflectance[i], 0.0, 0.9999);
    k[i] = 2 * std::sqrt(r) / std::sqrt(1 - r);
  }
  return k;
}

bool FindNamedMetal(std::string_view name, ComplexIor* out) {
  for (const NamedMetal& m : kMetals) {
    if (name != m.name) continue;
    out->eta = m.eta;
    out->k = {std::max(0.0, m.k[0]), std::max(0.0, m.k[1]), std::max(0.0, m.k[2])};
    return true;
  }
  return false;
}

}  // namespace usd_scene_import
