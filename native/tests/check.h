/* Tiny assertion helpers shared by the C unit tests. */
#ifndef CHECK_H
#define CHECK_H

#include <stdio.h>

static int g_failed = 0, g_passed = 0;

#define CHECK(cond)                                                     \
  do {                                                                  \
    if (cond) g_passed++;                                               \
    else {                                                              \
      g_failed++;                                                       \
      fprintf(stderr, "  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
    }                                                                   \
  } while (0)

#define CHECK_EQ(a, b)                                                                              \
  do {                                                                                              \
    long _a = (long)(a), _b = (long)(b);                                                            \
    if (_a == _b) g_passed++;                                                                       \
    else {                                                                                          \
      g_failed++;                                                                                   \
      fprintf(stderr, "  FAIL %s:%d: %s == %s (%ld != %ld)\n", __FILE__, __LINE__, #a, #b, _a, _b); \
    }                                                                                               \
  } while (0)

#define CHECK_STR(a, b)                                                                        \
  do {                                                                                         \
    const char *_a = (a), *_b = (b);                                                           \
    if (_a && _b && strcmp(_a, _b) == 0) g_passed++;                                           \
    else {                                                                                     \
      g_failed++;                                                                              \
      fprintf(stderr, "  FAIL %s:%d: %s == \"%s\" (got \"%s\")\n", __FILE__, __LINE__, #a,     \
              _b ? _b : "(null)", _a ? _a : "(null)");                                         \
    }                                                                                          \
  } while (0)

#define TEST(name) static void name(void)
#define RUN(name)                                                     \
  do {                                                                \
    int before = g_failed;                                            \
    name();                                                           \
    printf("%s %s\n", g_failed == before ? "ok  " : "FAIL", #name);   \
  } while (0)

#define CHECK_SUMMARY()                                             \
  (printf("\n%d passed, %d failed\n", g_passed, g_failed), g_failed ? 1 : 0)

#endif
