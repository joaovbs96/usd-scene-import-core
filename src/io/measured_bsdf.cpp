// Copyright 2025-2026 João Vítor Silva
// SPDX-License-Identifier: Apache-2.0
//
// Sources consulted: pbrt-v4 (Apache 2.0) src/pbrt/bxdfs.h and bxdfs.cpp
// (MeasuredBxDF: the fields it reads and the u^2 pi/2 elevation spacing of the
// NDF), Mitsuba 3's tensor file format description (field header layout and
// type codes) and the RGL material database's documentation. No code is
// copied. The method is described in measured_bsdf.h.

#include "usd_scene_import/io/measured_bsdf.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <map>

#include "usd_scene_import/io/spectrum_uplift.h"

namespace usd_scene_import {

namespace {

struct Field {
  uint8_t type = 0;
  uint64_t offset = 0;
  std::vector<uint64_t> shape;
  // The number of values; 0 when the product of the dimensions overflows, so a
  // shape that wraps around to a small count cannot pass the size checks.
  uint64_t Count() const {
    uint64_t n = 1;
    for (uint64_t s : shape) {
      if (s != 0 && n > UINT64_MAX / s) return 0;
      n *= s;
    }
    return n;
  }
};

// Little-endian reads (the format is little-endian on every platform).
uint64_t ReadLe(std::string_view b, size_t pos, int bytes) {
  uint64_t v = 0;
  for (int i = bytes - 1; i >= 0; --i) v = (v << 8) | static_cast<unsigned char>(b[pos + i]);
  return v;
}

// Mitsuba's Struct::Type codes for the two float types.
constexpr uint8_t kFloat32 = 10, kFloat64 = 11;

bool ParseFields(std::string_view b, std::map<std::string, Field>* fields, std::string* error) {
  static constexpr char kMagic[] = "tensor_file";  // 11 characters and a NUL
  if (b.size() < 18 || std::memcmp(b.data(), kMagic, 12) != 0) {
    *error = "not a tensor file";
    return false;
  }
  const uint64_t count = ReadLe(b, 14, 4);
  size_t pos = 18;
  for (uint64_t f = 0; f < count; ++f) {
    if (pos + 2 > b.size()) break;
    const size_t name_len = ReadLe(b, pos, 2);
    pos += 2;
    if (pos + name_len + 11 > b.size()) break;
    const std::string name(b.substr(pos, name_len));
    pos += name_len;
    Field field;
    const size_t ndim = ReadLe(b, pos, 2);
    field.type = static_cast<uint8_t>(b[pos + 2]);
    field.offset = ReadLe(b, pos + 3, 8);
    pos += 11;
    if (ndim > 8 || pos + 8 * ndim > b.size()) break;
    for (size_t d = 0; d < ndim; ++d, pos += 8) field.shape.push_back(ReadLe(b, pos, 8));
    (*fields)[name] = std::move(field);
  }
  if (fields->size() != count) {
    *error = "the tensor file's field list is truncated";
    return false;
  }
  return true;
}

// The values of a float field as doubles; false for another type or a field
// that runs past the end of the file.
bool Values(std::string_view b, const Field& f, std::vector<double>* out) {
  const int size = f.type == kFloat32 ? 4 : f.type == kFloat64 ? 8 : 0;
  const uint64_t n = f.Count();
  if (!size || n == 0 || n > b.size() || f.offset > b.size() || n * size > b.size() - f.offset)
    return false;
  out->resize(n);
  for (uint64_t i = 0; i < n; ++i) {
    const uint64_t bits = ReadLe(b, f.offset + i * size, size);
    if (size == 4) {
      const uint32_t u = static_cast<uint32_t>(bits);
      float v;
      std::memcpy(&v, &u, 4);
      (*out)[i] = v;
    } else {
      double v;
      std::memcpy(&v, &bits, 8);
      (*out)[i] = v;
    }
    if (!std::isfinite((*out)[i])) return false;
  }
  return true;
}

}  // namespace

bool SummarizeMeasuredBsdf(std::string_view bytes, MeasuredBsdfSummary* out, std::string* error) {
  std::map<std::string, Field> fields;
  if (!ParseFields(bytes, &fields, error)) return false;
  std::vector<double> theta, wavelengths, spectra, ndf;
  auto read = [&](const char* name, std::vector<double>* v) {
    const auto it = fields.find(name);
    return it != fields.end() && Values(bytes, it->second, v);
  };
  if (!read("theta_i", &theta) || !read("wavelengths", &wavelengths) ||
      !read("spectra", &spectra) || !read("ndf", &ndf)) {
    *error = "the tensor file has no float theta_i, wavelengths, spectra or ndf table "
             "(an RGB-only table is not read)";
    return false;
  }
  const Field& sf = fields["spectra"];
  const Field& nf = fields["ndf"];
  // spectra: [phi_i, theta_i, wavelength, v, u]; ndf: [phi, theta].
  if (sf.shape.size() != 5 || sf.shape[1] != theta.size() || sf.shape[2] != wavelengths.size() ||
      nf.shape.size() != 2 || nf.shape[1] < 2 || theta.empty() || wavelengths.size() < 2) {
    *error = "the tensor file's tables have unexpected shapes";
    return false;
  }
  for (size_t i = 1; i < wavelengths.size(); ++i)
    if (!(wavelengths[i] > wavelengths[i - 1])) {
      *error = "the tensor file's wavelengths are not increasing";
      return false;
    }
  const uint64_t n_phi = sf.shape[0], n_theta = sf.shape[1], n_wl = sf.shape[2],
                 grid = sf.shape[3] * sf.shape[4];
  out->wavelengths = wavelengths;
  out->theta_i = theta;
  out->albedo.assign(n_theta, std::vector<double>(n_wl, 0.0));
  for (uint64_t p = 0; p < n_phi; ++p)
    for (uint64_t t = 0; t < n_theta; ++t)
      for (uint64_t w = 0; w < n_wl; ++w) {
        const double* cell = spectra.data() + ((p * n_theta + t) * n_wl + w) * grid;
        double sum = 0;
        for (uint64_t i = 0; i < grid; ++i) sum += cell[i];
        out->albedo[t][w] += sum / (grid * n_phi);
      }
  for (const std::vector<double>& row : out->albedo)
    for (double v : row)
      if (!std::isfinite(v)) {
        *error = "the tensor file's reflectance table is not finite";
        return false;
      }
  // The NDF over its elevations theta = u^2 pi/2 (u uniform on [0, 1]),
  // averaged over the azimuths, normalised by its projected integral.
  const uint64_t rows = nf.shape[0], n = nf.shape[1];
  std::vector<double> d(n, 0.0), th(n);
  for (uint64_t r = 0; r < rows; ++r)
    for (uint64_t i = 0; i < n; ++i) d[i] += ndf[r * n + i] / rows;
  for (uint64_t i = 0; i < n; ++i) {
    const double u = static_cast<double>(i) / (n - 1);
    th[i] = u * u * kPi / 2;
  }
  double integral = 0;
  for (uint64_t i = 1; i < n; ++i) {
    auto f = [&](uint64_t k) { return d[k] * std::cos(th[k]) * std::sin(th[k]) * 2 * kPi; };
    integral += 0.5 * (f(i) + f(i - 1)) * (th[i] - th[i - 1]);
  }
  if (!(integral > 0) || !(d[0] > 0)) {
    *error = "the tensor file's NDF is empty";
    return false;
  }
  out->alpha = 1 / std::sqrt(kPi * d[0] / integral);
  if (!std::isfinite(integral) || !std::isfinite(out->alpha)) {
    *error = "the tensor file's NDF is not finite";
    return false;
  }
  return true;
}


const char kMeasuredBsdfNote[] =
    "measured: the tabulated BSDF is reduced to one OpenPBR lobe: its albedo at normal incidence "
    "as the colour, the width of its microfacet distribution's peak as the roughness, and a "
    "diffuse, dielectric or metal lobe chosen from that width and from whether the albedo grows "
    "toward grazing; the angular shape and colour shifts of the measurement are approximate";

namespace {

// Linear Rec. 709 of an albedo spectrum: linear between the samples, zero
// outside them, weighted by D65 (a flat spectrum of value v gives (v, v, v)),
// negative channels clamped to 0.
Vec3 AlbedoRgb(const std::vector<double>& wavelengths, const std::vector<double>& raw) {
  std::vector<double> albedo(raw.size());
  for (size_t i = 0; i < raw.size(); ++i) albedo[i] = std::max(0.0, raw[i]);
  auto at = [&](double nm) {
    if (nm < wavelengths.front() || nm > wavelengths.back()) return 0.0;
    const size_t i = static_cast<size_t>(
        std::lower_bound(wavelengths.begin(), wavelengths.end(), nm) - wavelengths.begin());
    if (i == 0) return albedo.front();
    const double t = (nm - wavelengths[i - 1]) / (wavelengths[i] - wavelengths[i - 1]);
    return albedo[i - 1] + t * (albedo[i] - albedo[i - 1]);
  };
  Vec3 c = ReflectanceToLinearSrgb(at);
  for (double& v : c) v = std::max(0.0, v);
  return c;
}

double Luminance(const Vec3& c) { return 0.2126 * c[0] + 0.7152 * c[1] + 0.0722 * c[2]; }

}  // namespace

MeasuredBsdfLobe FitMeasuredBsdfLobe(const MeasuredBsdfSummary& summary) {
  MeasuredBsdfLobe lobe;
  Vec3 head_on = AlbedoRgb(summary.wavelengths, summary.albedo.front());
  for (double& v : head_on) v = std::clamp(v, 0.0, 1.0);
  // The last elevation is usually grazing (pi/2), where the table holds
  // little; the one before it shows the trend toward grazing.
  const size_t g = summary.albedo.size() >= 2 ? summary.albedo.size() - 2 : 0;
  const Vec3 grazing = AlbedoRgb(summary.wavelengths, summary.albedo[g]);
  lobe.albedo = head_on;
  lobe.alpha = std::clamp(summary.alpha, 0.0, 1.0);
  if (summary.alpha >= kMeasuredBsdfDiffuseAlpha) {
    lobe.kind = MeasuredBsdfLobe::Kind::kDiffuse;
    lobe.base_color = head_on;
  } else if (g > 0 && Luminance(grazing) > Luminance(head_on)) {
    // Reflection that grows toward grazing: a dielectric's Fresnel over a
    // coloured body, whose specular layer is OpenPBR's default.
    lobe.kind = MeasuredBsdfLobe::Kind::kDielectric;
    for (size_t i = 0; i < 3; ++i)
      lobe.base_color[i] = std::clamp(
          (head_on[i] - kMeasuredBsdfDielectricF0) / (1 - kMeasuredBsdfDielectricF0), 0.0, 1.0);
  } else {
    lobe.kind = MeasuredBsdfLobe::Kind::kMetal;
    lobe.base_color = head_on;
  }
  return lobe;
}

SurfaceSpec MeasuredBsdfSpec(const MeasuredBsdfLobe& lobe) {
  SurfaceSpec spec;
  spec.SetColor("base_color", lobe.base_color);
  switch (lobe.kind) {
    case MeasuredBsdfLobe::Kind::kDiffuse:
      spec.SetFloat("specular_weight", 0);
      break;
    case MeasuredBsdfLobe::Kind::kDielectric:
      spec.SetFloat("specular_roughness", std::sqrt(lobe.alpha));
      break;
    case MeasuredBsdfLobe::Kind::kMetal:
      spec.SetFloat("base_metalness", 1);
      spec.SetFloat("specular_roughness", std::sqrt(lobe.alpha));
      break;
  }
  return spec;
}

bool MeasuredBsdfToOpenPbr(std::string_view bytes, SurfaceSpec* spec, std::string* error,
                           MeasuredBsdfLobe* lobe) {
  MeasuredBsdfSummary summary;
  if (!SummarizeMeasuredBsdf(bytes, &summary, error)) return false;
  const MeasuredBsdfLobe fit = FitMeasuredBsdfLobe(summary);
  *spec = MeasuredBsdfSpec(fit);
  if (lobe) *lobe = fit;
  return true;
}

}  // namespace usd_scene_import
