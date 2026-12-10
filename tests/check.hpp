#pragma once

#include <cstdio>
#include <cstdlib>

inline int g_failures = 0;

inline bool same_value(long long a, long long b) { return a == b; }

#define CHECK(cond)                                                        \
  do {                                                                     \
    if (!(cond)) {                                                         \
      std::fprintf(stderr, "%s:%d: CHECK(%s) failed\n", __FILE__, __LINE__, \
                   #cond);                                                 \
      ++g_failures;                                                        \
    }                                                                      \
  } while (0)

#define CHECK_EQ(a, b)                                                       \
  do {                                                                       \
    const long long va_ = static_cast<long long>(a);                         \
    const long long vb_ = static_cast<long long>(b);                         \
    if (!same_value(va_, vb_)) {                                             \
      std::fprintf(stderr, "%s:%d: CHECK_EQ(%s, %s) failed: %lld vs %lld\n", \
                   __FILE__, __LINE__, #a, #b, (long long)va_,               \
                   (long long)vb_);                                          \
      ++g_failures;                                                          \
    }                                                                        \
  } while (0)

inline int finish() {
  if (g_failures) {
    std::fprintf(stderr, "%d check(s) failed\n", g_failures);
    return EXIT_FAILURE;
  }
  return EXIT_SUCCESS;
}
