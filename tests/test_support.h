// Copyright 2025-2026 João Vítor Silva
// SPDX-License-Identifier: Apache-2.0
//
// A minimal test runner: TEST(name) { CHECK(...); } and RUN_ALL_TESTS().

#ifndef USD_SCENE_IMPORT_TESTS_TEST_SUPPORT_H
#define USD_SCENE_IMPORT_TESTS_TEST_SUPPORT_H

#include <cmath>
#include <cstdio>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace test_support {

struct Case {
  std::string name;
  std::function<void()> run;
};

inline std::vector<Case>& Cases() {
  static std::vector<Case> cases;
  return cases;
}

inline int& Failures() {
  static int failures = 0;
  return failures;
}

struct Registrar {
  Registrar(const char* name, std::function<void()> run) {
    Cases().push_back({name, std::move(run)});
  }
};

inline void Fail(const char* file, int line, const std::string& what) {
  std::fprintf(stderr, "  FAILED %s:%d: %s\n", file, line, what.c_str());
  ++Failures();
}

inline int RunAll() {
  int failed_cases = 0;
  for (const Case& c : Cases()) {
    const int before = Failures();
    std::printf("[ RUN  ] %s\n", c.name.c_str());
    c.run();
    if (Failures() != before) {
      ++failed_cases;
      std::printf("[ FAIL ] %s\n", c.name.c_str());
    } else {
      std::printf("[  OK  ] %s\n", c.name.c_str());
    }
  }
  std::printf("%zu tests, %d failed\n", Cases().size(), failed_cases);
  return failed_cases == 0 ? 0 : 1;
}

}  // namespace test_support

#define TEST(name)                                                  \
  static void name();                                               \
  static test_support::Registrar registrar_##name(#name, name);     \
  static void name()

#define CHECK(cond)                                                          \
  do {                                                                       \
    if (!(cond)) test_support::Fail(__FILE__, __LINE__, "CHECK(" #cond ")"); \
  } while (0)

#define CHECK_EQ(a, b)                                                                  \
  do {                                                                                  \
    if (!((a) == (b))) test_support::Fail(__FILE__, __LINE__, "CHECK_EQ(" #a ", " #b ")"); \
  } while (0)

#define CHECK_NEAR(a, b, eps)                                                          \
  do {                                                                                 \
    const double a_ = (a), b_ = (b);                                                   \
    if (!(std::fabs(a_ - b_) <= (eps)))                                                \
      test_support::Fail(__FILE__, __LINE__,                                           \
                         "CHECK_NEAR(" #a ", " #b ") got " + std::to_string(a_) +      \
                             " vs " + std::to_string(b_));                             \
  } while (0)

#define RUN_ALL_TESTS() test_support::RunAll()

#endif  // USD_SCENE_IMPORT_TESTS_TEST_SUPPORT_H
