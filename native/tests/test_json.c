#include <stdlib.h>
#include <string.h>

#include "check.h"
#include "json.h"

static char *roundtrip(const char *in, int pretty) {
  json_value *v = json_parse(in, strlen(in), NULL);
  if (!v) return NULL;
  char *out = json_write(v, pretty, NULL);
  json_free(v);
  return out;
}

TEST(parses_scalars_and_writes_compact) {
  char *s = roundtrip(" {\"id\":1,\"cmd\":\"get\",\"code\":16,\"ok\":true,\"x\":null} ", 0);
  CHECK_STR(s, "{\"id\":1,\"cmd\":\"get\",\"code\":16,\"ok\":true,\"x\":null}");
  free(s);
}

TEST(integers_and_fractions) {
  json_value *v = json_parse("[16, 16.5, -3, 65535, 1e2, 9007199254740993]", 44, NULL);
  long n = 0;
  CHECK(json_integer(json_array_get(v, 0), 0, 255, &n) && n == 16);
  CHECK(!json_integer(json_array_get(v, 1), 0, 255, &n));
  CHECK(!json_integer(json_array_get(v, 2), 0, 255, &n));
  CHECK(json_integer(json_array_get(v, 3), 0, 65535, &n) && n == 65535);
  CHECK(json_integer(json_array_get(v, 4), 0, 255, &n) && n == 100);
  json_free(v);
}

TEST(strings_escapes_and_unicode) {
  const char *in = "\"a\\\"b\\\\c\\n\\u00e9\\ud83d\\ude00\\u0001\"";
  json_value *v = json_parse(in, strlen(in), NULL);
  size_t len = 0;
  const char *s = json_string(v, &len);
  CHECK(s && len == 13 && memcmp(s, "a\"b\\c\n\xc3\xa9\xf0\x9f\x98\x80\x01", 13) == 0);
  char *out = json_write(v, 0, NULL);
  CHECK_STR(out, "\"a\\\"b\\\\c\\n\xc3\xa9\xf0\x9f\x98\x80\\u0001\"");
  free(out);
  json_free(v);
}

TEST(rejects_malformed_input) {
  const char *bad[] = {"", "{", "{\"a\":}", "[1,]", "{\"a\" 1}", "01", "1.", "-", "tru",
                       "\"\\ud800\"", "\"\x01\"", "\"\xff\"", "[1] 2", "{\"a\":1,}", "nul",
                       "1e+", "-01", "1e9999", "\"\\udc00\"", "\"\\ud800\\u0041\"",
                       "\"\xc0\x80\"", "\"\xed\xa0\x80\"", "\"\xf4\x90\x80\x80\""};
  for (size_t i = 0; i < sizeof bad / sizeof *bad; i++) {
    const char *err = NULL;
    json_value *v = json_parse(bad[i], strlen(bad[i]), &err);
    CHECK(v == NULL && err != NULL);
    json_free(v);
  }
}

TEST(depth_limit) {
  char deep[200];
  memset(deep, '[', 33); memset(deep + 33, ']', 33); deep[66] = 0;
  CHECK(json_parse(deep, 66, NULL) == NULL);
  memset(deep, '[', 32); memset(deep + 32, ']', 32); deep[64] = 0;
  json_value *ok = json_parse(deep, 64, NULL);
  CHECK(ok != NULL);
  json_free(ok);
}

TEST(builds_objects_and_pretty_sorted) {
  json_value *o = json_new_object();
  json_object_set(o, "ok", json_new_bool(1));
  json_object_set(o, "id", json_new_number(1));
  json_value *arr = json_new_array();
  json_array_append(arr, json_new_number(3));
  json_object_set(o, "list", arr);
  json_object_set(o, "id", json_new_number(2)); /* replaces */
  char *out = json_write(o, 1, NULL);
  CHECK_STR(out, "{\n  \"id\" : 2,\n  \"list\" : [\n    3\n  ],\n  \"ok\" : true\n}");
  free(out);
  json_free(o);
}

TEST(latin1_strings) {
  json_value *v = json_new_string_latin1("caf\xe9", 4);
  size_t len = 0;
  const char *s = json_string(v, &len);
  CHECK(len == 5 && memcmp(s, "caf\xc3\xa9", 5) == 0);
  json_free(v);
}

TEST(duplicate_keys_last_wins) {
  json_value *v = json_parse("{\"a\":1,\"a\":2}", 13, NULL);
  long n = 0;
  CHECK(json_integer(json_object_get(v, "a"), 0, 9, &n) && n == 2);
  CHECK_EQ(json_object_size(v), 1);
  json_free(v);
}

/* Seeded mutation fuzz: random edits of valid documents must never crash or leak (ASan). */
TEST(mutation_fuzz) {
  const char *seeds[] = {"{\"id\":1,\"cmd\":\"getMany\",\"codes\":[16,18,20]}",
                         "{\"s\":\"\\u00e9\\n\",\"n\":-1.5e3,\"a\":[true,false,null,{}]}"};
  unsigned rng = 12345;
  char buf[256];
  for (int iter = 0; iter < 20000; iter++) {
    const char *seed = seeds[iter % 2];
    size_t n = strlen(seed);
    memcpy(buf, seed, n);
    for (int k = 0; k < 1 + iter % 4; k++) {
      rng = rng * 1103515245u + 12345u;
      buf[(rng >> 8) % n] = (char)(rng >> 16);
    }
    json_value *v = json_parse(buf, n, NULL);
    if (v) { char *w = json_write(v, iter & 1, NULL); free(w); }
    json_free(v);
  }
  CHECK(1);
}

int main(void) {
  RUN(parses_scalars_and_writes_compact);
  RUN(integers_and_fractions);
  RUN(strings_escapes_and_unicode);
  RUN(rejects_malformed_input);
  RUN(depth_limit);
  RUN(builds_objects_and_pretty_sorted);
  RUN(latin1_strings);
  RUN(duplicate_keys_last_wins);
  RUN(mutation_fuzz);
  return CHECK_SUMMARY();
}
