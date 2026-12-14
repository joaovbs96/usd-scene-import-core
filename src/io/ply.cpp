// Copyright 2025-2026 João Vítor Silva
// SPDX-License-Identifier: Apache-2.0

#include "usd_scene_import/io/ply.h"

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <istream>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "memory_stream.h"

// The PLY body reader (vendored, public domain).
#define TINYPLY_IMPLEMENTATION
#include <tinyply.h>

namespace usd_scene_import {

namespace {

enum class Format { kAscii, kLittle, kBig };
enum class Type { kI8, kU8, kI16, kU16, kI32, kU32, kF32, kF64 };

struct Property {
  std::string name;
  bool list = false;
  Type count_type = Type::kU8;
  Type type = Type::kF32;
};

struct Element {
  std::string name;
  size_t count = 0;
  int line = 0;
  std::vector<Property> props;
};

size_t TypeSize(Type t) {
  switch (t) {
    case Type::kI8:
    case Type::kU8: return 1;
    case Type::kI16:
    case Type::kU16: return 2;
    case Type::kI32:
    case Type::kU32:
    case Type::kF32: return 4;
    case Type::kF64: return 8;
  }
  return 1;
}

bool IsFloatType(Type t) { return t == Type::kF32 || t == Type::kF64; }

bool ParseType(const std::string& s, Type* t) {
  struct Entry {
    const char* name;
    Type type;
  };
  static const Entry kTypes[] = {{"char", Type::kI8},    {"int8", Type::kI8},
                                 {"uchar", Type::kU8},   {"uint8", Type::kU8},
                                 {"short", Type::kI16},  {"int16", Type::kI16},
                                 {"ushort", Type::kU16}, {"uint16", Type::kU16},
                                 {"int", Type::kI32},    {"int32", Type::kI32},
                                 {"uint", Type::kU32},   {"uint32", Type::kU32},
                                 {"float", Type::kF32},  {"float32", Type::kF32},
                                 {"double", Type::kF64}, {"float64", Type::kF64}};
  for (const Entry& e : kTypes)
    if (s == e.name) {
      *t = e.type;
      return true;
    }
  return false;
}

std::vector<std::string> Words(std::string_view line) {
  std::vector<std::string> out;
  size_t i = 0;
  while (i < line.size()) {
    while (i < line.size() && (line[i] == ' ' || line[i] == '\t' || line[i] == '\r')) ++i;
    size_t j = i;
    while (j < line.size() && line[j] != ' ' && line[j] != '\t' && line[j] != '\r') ++j;
    if (j > i) out.emplace_back(line.substr(i, j - i));
    i = j;
  }
  return out;
}

bool ParseCount(const std::string& s, size_t* out) {
  if (s.empty() || s.size() > 12) return false;
  size_t v = 0;
  for (char c : s) {
    if (c < '0' || c > '9') return false;
    v = v * 10 + static_cast<size_t>(c - '0');
  }
  *out = v;
  return true;
}

struct Slots {
  int x = -1, y = -1, z = -1, nx = -1, ny = -1, nz = -1;
  int u = -1, v = -1, r = -1, g = -1, b = -1;
};

// Vertex or face properties that become a MeshAttribute: the slots of its components.
struct AttributeSlots {
  std::string name;
  std::vector<int> slots;
  bool color = false;  // the _r _g _b _a scheme: 8-bit integers are scaled to 0..1
};

// Groups the scalar properties that are not in `used`. Consecutive properties
// `<prefix>_<s>` whose suffixes follow one scheme (x y z w, r g b a, 0 1 2 3 or
// 1 2 3 4) from its first suffix form one attribute named `prefix` with up to
// four components (one is enough, except for r g b a); any other property is
// an attribute of its own.
std::vector<AttributeSlots> GroupAttributes(const std::vector<Property>& props,
                                            const std::vector<bool>& used) {
  static const char* const kSchemes[4][4] = {
      {"x", "y", "z", "w"}, {"r", "g", "b", "a"}, {"0", "1", "2", "3"}, {"1", "2", "3", "4"}};
  std::vector<AttributeSlots> out;
  size_t i = 0;
  while (i < props.size()) {
    if (used[i] || props[i].list) {
      ++i;
      continue;
    }
    const std::string& name = props[i].name;
    const size_t cut = name.rfind('_');
    AttributeSlots a;
    if (cut != std::string::npos && cut > 0) {
      const std::string prefix = name.substr(0, cut), suffix = name.substr(cut + 1);
      for (int scheme = 0; scheme < 4 && a.slots.empty(); ++scheme) {
        if (suffix != kSchemes[scheme][0]) continue;
        size_t j = i;
        int k = 0;
        while (k < 4 && j < props.size() && !used[j] && !props[j].list &&
               props[j].name == prefix + "_" + kSchemes[scheme][k]) {
          a.slots.push_back(static_cast<int>(j));
          ++j;
          ++k;
        }
        // A lone _x, _0 or _1 component is still named by its prefix, as
        // Mitsuba 3 names it; a lone _r keeps its full name.
        if (a.slots.size() >= 2 || scheme != 1) {
          a.name = prefix;
          a.color = scheme == 1;
        } else {
          a.slots.clear();
        }
      }
    }
    if (a.slots.empty()) {
      a.name = name;
      a.slots.push_back(static_cast<int>(i));
    }
    i = static_cast<size_t>(a.slots.back()) + 1;
    out.push_back(std::move(a));
  }
  return out;
}

int IndexOf(const std::vector<Property>& props, std::initializer_list<const char*> names) {
  for (const char* n : names)
    for (size_t i = 0; i < props.size(); ++i)
      if (!props[i].list && props[i].name == n) return static_cast<int>(i);
  return -1;
}

// One value of a tinyply buffer as a double, whatever its type.
double Value(const tinyply::PlyData& d, size_t i) {
  const uint8_t* p = d.buffer.get_const();
  auto get = [&](auto zero) {
    decltype(zero) v;
    std::memcpy(&v, p + i * sizeof(v), sizeof(v));
    return static_cast<double>(v);
  };
  switch (d.t) {
    case tinyply::Type::INT8: return get(int8_t());
    case tinyply::Type::UINT8: return get(uint8_t());
    case tinyply::Type::INT16: return get(int16_t());
    case tinyply::Type::UINT16: return get(uint16_t());
    case tinyply::Type::INT32: return get(int32_t());
    case tinyply::Type::UINT32: return get(uint32_t());
    case tinyply::Type::FLOAT32: return get(float());
    case tinyply::Type::FLOAT64: return get(double());
    case tinyply::Type::INVALID: break;
  }
  return 0;
}

// tinyply reads an ASCII body twice: first as whitespace-separated words, to
// size its buffers, then as typed numbers. A word that is not one whole number
// ("0+200", "1-2", or "1.5" for an integer) is one word in the first pass and
// two numbers in the second; the passes then disagree on later list lengths and
// the second writes past its buffers. The body is walked here as tinyply walks
// it and refused unless every word is one whole number of its property's type.
bool AsciiWordsAreWholeNumbers(std::string_view body, const std::vector<Element>& elements) {
  size_t pos = 0;
  std::string_view word;
  auto next_word = [&]() {
    auto space = [](char c) { return c == ' ' || (c >= '\t' && c <= '\r'); };
    while (pos < body.size() && space(body[pos])) ++pos;
    const size_t start = pos;
    while (pos < body.size() && !space(body[pos])) ++pos;
    word = body.substr(start, pos - start);
    return pos > start;
  };
  auto digits = [&](size_t i) {
    size_t n = 0;
    while (i + n < word.size() && word[i + n] >= '0' && word[i + n] <= '9') ++n;
    return n;
  };
  auto whole = [&](Type t) {
    size_t i = word[0] == '+' || word[0] == '-' ? 1 : 0;
    size_t n = digits(i);
    i += n;
    if (!IsFloatType(t)) return n > 0 && i == word.size();
    if (i < word.size() && word[i] == '.') {
      const size_t f = digits(i + 1);
      n += f;
      i += 1 + f;
    }
    if (n == 0) return false;
    if (i < word.size() && (word[i] == 'e' || word[i] == 'E')) {
      ++i;
      if (i < word.size() && (word[i] == '+' || word[i] == '-')) ++i;
      const size_t e = digits(i);
      if (e == 0) return false;
      i += e;
    }
    return i == word.size();
  };
  // tinyply keeps one 32-bit list length for the whole body and stores each
  // count into its first bytes only, as many as the count type has: a count
  // after a wider one keeps the wider one's upper bytes. That is copied here.
  uint32_t list_size = 0;
  for (const Element& e : elements)
    for (size_t row = 0; row < e.count; ++row)
      for (const Property& p : e.props) {
        uint32_t values = 1;
        if (p.list) {
          if (!next_word() || !whole(p.count_type) || word[0] == '-') return false;
          uint64_t max = 0;
          switch (p.count_type) {
            case Type::kI8: max = 127; break;
            case Type::kU8: max = 255; break;
            case Type::kI16: max = 32767; break;
            case Type::kU16: max = 65535; break;
            case Type::kI32: max = 2147483647; break;
            default: max = 4294967295u; break;
          }
          uint64_t count = 0;
          for (char c : word) {
            if (c == '+') continue;
            count = count * 10 + static_cast<uint64_t>(c - '0');
            if (count > max) return false;
          }
          const uint32_t count32 = static_cast<uint32_t>(count);
          const size_t size = TypeSize(p.count_type);
          if (size == 1) {
            const uint8_t v = static_cast<uint8_t>(count32);
            std::memcpy(&list_size, &v, 1);
          } else if (size == 2) {
            const uint16_t v = static_cast<uint16_t>(count32);
            std::memcpy(&list_size, &v, 2);
          } else {
            list_size = count32;
          }
          values = list_size;
        }
        for (uint32_t i = 0; i < values; ++i)
          if (!next_word() || !whole(p.type)) return false;
      }
  return true;
}

// Whether tinyply read the header as the validation above did.
bool SameLayout(const std::vector<tinyply::PlyElement>& theirs, const std::vector<Element>& ours) {
  if (theirs.size() != ours.size()) return false;
  for (size_t e = 0; e < ours.size(); ++e) {
    if (theirs[e].name != ours[e].name || theirs[e].size != ours[e].count ||
        theirs[e].properties.size() != ours[e].props.size())
      return false;
    for (size_t p = 0; p < ours[e].props.size(); ++p)
      if (theirs[e].properties[p].name != ours[e].props[p].name ||
          theirs[e].properties[p].isList != ours[e].props[p].list)
        return false;
  }
  return true;
}

}  // namespace

bool ReadPly(std::string_view bytes, MeshData* mesh, Problems* problems) {
  // --- Header: validated here, for messages with line numbers and to bound
  // the allocation before tinyply reads it ---------------------------------------------------------------------------------------------
  size_t pos = 0;
  int line_no = 0;
  auto next_line = [&](std::string_view* line) {
    if (pos >= bytes.size()) return false;
    size_t end = bytes.find('\n', pos);
    if (end == std::string_view::npos) end = bytes.size();
    *line = bytes.substr(pos, end - pos);
    pos = end < bytes.size() ? end + 1 : end;
    ++line_no;
    return true;
  };
  auto fail = [&](int line, const std::string& message) {
    AddError(problems, line, message);
    return false;
  };

  std::string_view line;
  if (!next_line(&line) || Words(line) != std::vector<std::string>{"ply"})
    return fail(1, "not a PLY file (the first line is not 'ply')");

  Format format = Format::kAscii;
  bool have_format = false, header_done = false;
  std::vector<Element> elements;
  while (next_line(&line)) {
    const std::vector<std::string> w = Words(line);
    if (w.empty()) continue;
    if (w[0] == "comment" || w[0] == "obj_info") continue;
    if (w[0] == "format") {
      if (have_format) return fail(line_no, "PLY header has a second 'format' line");
      if (w.size() < 2) return fail(line_no, "PLY header: 'format' has no encoding");
      if (w[1] == "ascii") format = Format::kAscii;
      else if (w[1] == "binary_little_endian") format = Format::kLittle;
      else if (w[1] == "binary_big_endian") format = Format::kBig;
      else return fail(line_no, "PLY header: unknown format encoding");
      have_format = true;
    } else if (w[0] == "element") {
      Element e;
      e.line = line_no;
      if (w.size() != 3 || !ParseCount(w[2], &e.count))
        return fail(line_no, "PLY header: malformed 'element' line");
      e.name = w[1];
      elements.push_back(std::move(e));
    } else if (w[0] == "property") {
      if (elements.empty()) return fail(line_no, "PLY header: 'property' before any element");
      Property p;
      if (w.size() >= 2 && w[1] == "list") {
        if (w.size() != 5 || !ParseType(w[2], &p.count_type) || !ParseType(w[3], &p.type) ||
            IsFloatType(p.count_type))
          return fail(line_no, "PLY header: malformed list property");
        p.list = true;
        p.name = w[4];
      } else {
        if (w.size() != 3 || !ParseType(w[1], &p.type))
          return fail(line_no, "PLY header: malformed property (unknown type)");
        p.name = w[2];
      }
      elements.back().props.push_back(std::move(p));
    } else if (w[0] == "end_header") {
      header_done = true;
      break;
    } else {
      return fail(line_no, "PLY header: unknown keyword");
    }
  }
  if (!header_done) return fail(line_no, "PLY header has no 'end_header'");
  if (!have_format) return fail(line_no, "PLY header has no 'format' line");
  // tinyply finds the buffer of a property by a 32-bit hash of the element name
  // followed by the property name, over every element of the file: two entries
  // with one key (a repeated element or property name, or names whose
  // concatenations or hashes are equal) would write into one buffer sized for
  // one of them. Such a header is refused.
  {
    std::set<std::string> names;
    std::set<uint32_t> keys;
    for (const Element& e : elements) {
      if (!names.insert(e.name).second)
        return fail(e.line, "PLY header repeats an element name");
      for (const Property& p : e.props)
        if (!keys.insert(tinyply::hash_fnv1a(e.name + p.name)).second)
          return fail(e.line, "PLY header repeats a property name, or two names collide");
    }
  }

  // --- Body: read by tinyply -----------------------------------------------
  // The smallest body an element can have bounds the allocation: a header
  // that promises more elements than the bytes can hold is refused up front.
  size_t remaining = bytes.size() - pos;
  for (const Element& e : elements) {
    size_t min_bytes = 0;
    for (const Property& p : e.props)
      min_bytes += format == Format::kAscii ? 2 : TypeSize(p.list ? p.count_type : p.type);
    if (min_bytes == 0) min_bytes = 1;
    if (e.count > remaining / min_bytes)
      return fail(e.line, "PLY element '" + e.name + "' is larger than the file");
    remaining -= e.count * min_bytes;
  }
  if (format == Format::kAscii && !AsciiWordsAreWholeNumbers(bytes.substr(pos), elements))
    return fail(0, "PLY body is truncated or malformed");

  // The roles of the properties, from the header alone. The first element
  // named vertex and the first named face are read; other elements are skipped.
  const Element* vertex = nullptr;
  const Element* face = nullptr;
  for (const Element& e : elements) {
    if (e.name == "vertex" && !vertex) vertex = &e;
    if (e.name == "face" && !face) face = &e;
  }
  if (!vertex) return fail(line_no, "PLY file has no vertex element");
  Slots s;
  s.x = IndexOf(vertex->props, {"x"});
  s.y = IndexOf(vertex->props, {"y"});
  s.z = IndexOf(vertex->props, {"z"});
  if (s.x < 0 || s.y < 0 || s.z < 0)
    return fail(vertex->line, "PLY vertex element has no x, y, z properties");
  s.nx = IndexOf(vertex->props, {"nx"});
  s.ny = IndexOf(vertex->props, {"ny"});
  s.nz = IndexOf(vertex->props, {"nz"});
  const bool has_normals = s.nx >= 0 && s.ny >= 0 && s.nz >= 0;
  s.u = IndexOf(vertex->props, {"u", "s", "texture_u", "texture_s"});
  s.v = IndexOf(vertex->props, {"v", "t", "texture_v", "texture_t"});
  const bool has_uvs = s.u >= 0 && s.v >= 0;
  s.r = IndexOf(vertex->props, {"red", "r"});
  s.g = IndexOf(vertex->props, {"green", "g"});
  s.b = IndexOf(vertex->props, {"blue", "b"});
  const bool has_colors = s.r >= 0 && s.g >= 0 && s.b >= 0;
  std::vector<bool> vertex_used(vertex->props.size(), false);
  for (int slot : {s.x, s.y, s.z}) vertex_used[static_cast<size_t>(slot)] = true;
  if (has_normals)
    for (int slot : {s.nx, s.ny, s.nz}) vertex_used[static_cast<size_t>(slot)] = true;
  if (has_uvs)
    for (int slot : {s.u, s.v}) vertex_used[static_cast<size_t>(slot)] = true;
  if (has_colors) {
    for (int slot : {s.r, s.g, s.b}) vertex_used[static_cast<size_t>(slot)] = true;
    // The alpha of the colour is not kept.
    const int alpha = IndexOf(vertex->props, {"alpha", "a"});
    if (alpha >= 0) vertex_used[static_cast<size_t>(alpha)] = true;
  }
  const std::vector<AttributeSlots> attribute_slots = GroupAttributes(vertex->props, vertex_used);

  if (!face) return fail(line_no, "PLY file has no faces");
  int index_prop = -1;
  for (size_t i = 0; i < face->props.size(); ++i)
    if (face->props[i].list &&
        (face->props[i].name == "vertex_indices" || face->props[i].name == "vertex_index")) {
      index_prop = static_cast<int>(i);
      break;
    }
  if (index_prop < 0) return fail(face->line, "PLY face element has no vertex_indices list");
  std::vector<bool> face_used(face->props.size(), false);
  face_used[static_cast<size_t>(index_prop)] = true;
  const std::vector<AttributeSlots> face_slots = GroupAttributes(face->props, face_used);
  for (size_t i = 0; i < face->props.size(); ++i)
    if (face->props[i].list && static_cast<int>(i) != index_prop) {
      AddWarning(problems, face->line, "PLY face list properties other than the vertex list are ignored");
      break;
    }

  // tinyply reads the requested properties, one buffer each, and skips the
  // rest. It reports errors as exceptions; a binary body that ends early must
  // throw too, which the stream does once it reaches its end.
  std::vector<std::shared_ptr<tinyply::PlyData>> vdata(vertex->props.size()),
      fdata(face->props.size());
  try {
    tinyply::PlyFile file;
    MemoryStream in(bytes);
    if (!file.parse_header(in) || !SameLayout(file.get_elements(), elements))
      return fail(line_no, "PLY header is malformed");
    auto request = [&](const Element& e, int slot,
                       std::vector<std::shared_ptr<tinyply::PlyData>>* data) {
      auto& d = (*data)[static_cast<size_t>(slot)];
      if (!d) d = file.request_properties_from_element(e.name, {e.props[static_cast<size_t>(slot)].name});
    };
    for (size_t i = 0; i < vertex_used.size(); ++i)
      if (vertex_used[i] && !(has_colors && IndexOf(vertex->props, {"alpha", "a"}) == static_cast<int>(i)))
        request(*vertex, static_cast<int>(i), &vdata);
    for (const AttributeSlots& a : attribute_slots)
      for (int slot : a.slots) request(*vertex, slot, &vdata);
    request(*face, index_prop, &fdata);
    for (const AttributeSlots& a : face_slots)
      for (int slot : a.slots) request(*face, slot, &fdata);
    if (file.is_binary_file()) in.exceptions(std::ios::eofbit | std::ios::failbit | std::ios::badbit);
    file.read(in);
  } catch (const std::exception&) {
    // tinyply's messages may quote property names or values: not reported.
    return fail(0, "PLY body is truncated or malformed");
  }

  std::vector<std::array<float, 3>> points, normals, colors;
  std::vector<std::array<float, 2>> uvs;
  std::vector<int> counts, indices;
  std::vector<std::vector<float>> attribute_values(attribute_slots.size());  // per attribute
  std::vector<std::vector<float>> face_values(face_slots.size());  // per face kept, per attribute
  size_t dropped_faces = 0;
  points.reserve(vertex->count);
  if (has_normals) normals.reserve(vertex->count);
  if (has_uvs) uvs.reserve(vertex->count);
  if (has_colors) colors.reserve(vertex->count);
  auto vv = [&](int slot, size_t row) { return Value(*vdata[static_cast<size_t>(slot)], row); };
  for (size_t row = 0; row < vertex->count; ++row) {
    const std::array<float, 3> pt{static_cast<float>(vv(s.x, row)), static_cast<float>(vv(s.y, row)),
                                  static_cast<float>(vv(s.z, row))};
    if (!std::isfinite(pt[0]) || !std::isfinite(pt[1]) || !std::isfinite(pt[2]))
      return fail(vertex->line, "PLY vertex " + std::to_string(row) + " has a non-finite coordinate");
    points.push_back(pt);
    if (has_normals)
      normals.push_back({static_cast<float>(vv(s.nx, row)), static_cast<float>(vv(s.ny, row)),
                         static_cast<float>(vv(s.nz, row))});
    if (has_uvs) uvs.push_back({static_cast<float>(vv(s.u, row)), static_cast<float>(vv(s.v, row))});
    if (has_colors) {
      auto channel = [&](int slot) {
        const double v = vv(slot, row);
        return static_cast<float>(IsFloatType(vertex->props[static_cast<size_t>(slot)].type) ? v : v / 255.0);
      };
      colors.push_back({channel(s.r), channel(s.g), channel(s.b)});
    }
    for (size_t a = 0; a < attribute_slots.size(); ++a) {
      for (int slot : attribute_slots[a].slots) {
        double v = vv(slot, row);
        if (attribute_slots[a].color && vertex->props[static_cast<size_t>(slot)].type == Type::kU8)
          v /= 255.0;
        attribute_values[a].push_back(static_cast<float>(v));
      }
    }
  }

  // The vertex lists: one length per face, or one length for all.
  const tinyply::PlyData& list = *fdata[static_cast<size_t>(index_prop)];
  const size_t list_values = list.buffer.size_bytes() / TypeSize(face->props[static_cast<size_t>(index_prop)].type);
  const size_t uniform = face->count > 0 ? list_values / face->count : 0;
  size_t list_cursor = 0;
  for (size_t row = 0; row < face->count; ++row) {
    const size_t len = list.list_sizes.empty() ? uniform : list.list_sizes[row];
    std::vector<int> corners;
    corners.reserve(len);
    for (size_t k = 0; k < len; ++k) {
      const double v = Value(list, list_cursor + k);
      corners.push_back(!(v >= 0) || v > 2147483647.0 ? -1 : static_cast<int>(v));
    }
    list_cursor += len;
    bool ok = corners.size() >= 3;
    for (int idx : corners) ok = ok && idx >= 0;
    if (!ok) {
      ++dropped_faces;
      continue;
    }
    counts.push_back(static_cast<int>(corners.size()));
    indices.insert(indices.end(), corners.begin(), corners.end());
    for (size_t a = 0; a < face_slots.size(); ++a) {
      for (int slot : face_slots[a].slots) {
        double v = Value(*fdata[static_cast<size_t>(slot)], row);
        if (face_slots[a].color && face->props[static_cast<size_t>(slot)].type == Type::kU8) v /= 255.0;
        face_values[a].push_back(static_cast<float>(v));
      }
    }
  }
  if (counts.empty()) return fail(line_no, "PLY file has no faces");

  // Faces that point outside the vertex list are dropped, then the rest is
  // expanded to one value per face corner.
  MeshData out;
  out.points = std::move(points);
  for (const AttributeSlots& a : face_slots) {
    MeshAttribute attribute;
    attribute.name = a.name;
    attribute.components = static_cast<int>(a.slots.size());
    out.face_attributes.push_back(std::move(attribute));
  }
  size_t cursor = 0;
  for (size_t f = 0; f < counts.size(); ++f) {
    const int n = counts[f];
    bool ok = true;
    for (int k = 0; k < n; ++k) ok = ok && static_cast<size_t>(indices[cursor + k]) < out.points.size();
    if (ok) {
      out.face_vertex_counts.push_back(n);
      for (int k = 0; k < n; ++k) out.face_vertex_indices.push_back(indices[cursor + k]);
      for (size_t a = 0; a < out.face_attributes.size(); ++a) {
        const size_t c = static_cast<size_t>(out.face_attributes[a].components);
        const float* v = face_values[a].data() + f * c;
        out.face_attributes[a].values.insert(out.face_attributes[a].values.end(), v, v + c);
      }
    } else {
      ++dropped_faces;
    }
    cursor += static_cast<size_t>(n);
  }
  if (dropped_faces > 0)
    AddWarning(problems, 0,
               std::to_string(dropped_faces) +
                   " PLY face(s) with fewer than 3 corners or an invalid index were dropped");
  if (out.face_vertex_counts.empty()) return fail(line_no, "PLY file has no usable faces");

  for (const AttributeSlots& a : attribute_slots) {
    MeshAttribute attribute;
    attribute.name = a.name;
    attribute.components = static_cast<int>(a.slots.size());
    out.attributes.push_back(std::move(attribute));
  }
  for (int idx : out.face_vertex_indices) {
    const size_t i = static_cast<size_t>(idx);
    if (has_normals) out.normals.push_back(normals[i]);
    if (has_uvs) out.uvs.push_back(uvs[i]);
    if (has_colors) out.corner_colors.push_back(colors[i]);
    for (size_t a = 0; a < out.attributes.size(); ++a) {
      const size_t n = static_cast<size_t>(out.attributes[a].components);
      const float* v = attribute_values[a].data() + i * n;
      out.attributes[a].values.insert(out.attributes[a].values.end(), v, v + n);
    }
  }
  out.normals_per_corner = has_normals;
  out.ComputeExtent();
  *mesh = std::move(out);
  return true;
}

}  // namespace usd_scene_import
