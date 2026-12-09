/* Unit tests for the DDC/CI protocol layer and operations (no hardware needed). */
#include <stdio.h>
#include <string.h>

#include "ddc.h"
#include "mock_monitor.h"

static int g_failed = 0, g_passed = 0;

#define CHECK(cond)                                                       \
  do {                                                                    \
    if (cond) g_passed++;                                                 \
    else {                                                                \
      g_failed++;                                                         \
      fprintf(stderr, "  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);   \
    }                                                                     \
  } while (0)

#define CHECK_EQ(a, b)                                                                     \
  do {                                                                                     \
    long _a = (long)(a), _b = (long)(b);                                                   \
    if (_a == _b) g_passed++;                                                              \
    else {                                                                                 \
      g_failed++;                                                                          \
      fprintf(stderr, "  FAIL %s:%d: %s == %s (%ld != %ld)\n", __FILE__, __LINE__, #a, #b, _a, _b); \
    }                                                                                      \
  } while (0)

#define TEST(name) static void name(void)
#define RUN(name)                      \
  do {                                 \
    int before = g_failed;             \
    name();                            \
    printf("%s %s\n", g_failed == before ? "ok  " : "FAIL", #name); \
  } while (0)

/* ---- protocol ---- */

TEST(builds_get_vcp_packet) {
  uint8_t p[8];
  CHECK_EQ(ddc_build_get_vcp(0x10, p, sizeof p), 4);
  const uint8_t want[4] = {0x82, 0x01, 0x10, 0xAC};
  CHECK(memcmp(p, want, 4) == 0);
}

TEST(builds_set_vcp_packet) {
  uint8_t p[8];
  CHECK_EQ(ddc_build_set_vcp(0x10, 50, p, sizeof p), 6);
  const uint8_t want[6] = {0x84, 0x03, 0x10, 0x00, 0x32, 0x9A};
  CHECK(memcmp(p, want, 6) == 0);
  CHECK_EQ(ddc_build_set_vcp(0x60, 0x1234, p, sizeof p), 6);
  CHECK_EQ(p[3], 0x12);
  CHECK_EQ(p[4], 0x34);
}

TEST(builds_caps_request) {
  uint8_t p[8];
  CHECK_EQ(ddc_build_caps_request(0, p, sizeof p), 5);
  const uint8_t want[5] = {0x83, 0xF3, 0x00, 0x00, 0x4F};
  CHECK(memcmp(p, want, 5) == 0);
  CHECK_EQ(ddc_build_caps_request(0x0134, p, sizeof p), 5);
  CHECK_EQ(p[2], 0x01);
  CHECK_EQ(p[3], 0x34);
}

TEST(rejects_too_small_buffer) {
  uint8_t p[3];
  CHECK_EQ(ddc_build_get_vcp(0x10, p, sizeof p), 0);
  CHECK_EQ(ddc_build_request(NULL, 1, p, sizeof p), 0);
}

/* Bytes captured from the DELL U3425WE: brightness 60 of 100. */
static const uint8_t REAL_BRIGHTNESS[11] = {0x6E, 0x88, 0x02, 0x00, 0x10, 0x00, 0x00, 0x64, 0x00, 0x3C, 0xFC};

TEST(parses_real_vcp_reply) {
  ddc_vcp_value v;
  CHECK_EQ(ddc_parse_vcp_reply(REAL_BRIGHTNESS, sizeof REAL_BRIGHTNESS, 0x10, &v), DDC_OK);
  CHECK_EQ(v.current, 60);
  CHECK_EQ(v.max, 100);
  CHECK_EQ(v.type, 0);
}

TEST(detects_bad_replies) {
  uint8_t r[11];
  memcpy(r, REAL_BRIGHTNESS, sizeof r);
  r[9] = 0x3D; /* flip a value bit, checksum no longer matches */
  CHECK_EQ(ddc_parse_vcp_reply(r, sizeof r, 0x10, NULL), DDC_ERR_CHECKSUM);
  CHECK_EQ(ddc_parse_vcp_reply(REAL_BRIGHTNESS, sizeof REAL_BRIGHTNESS, 0x12, NULL), DDC_ERR_MISMATCH);
  const uint8_t null_msg[11] = {0x6E, 0x80, 0xBE};
  CHECK_EQ(ddc_parse_vcp_reply(null_msg, sizeof null_msg, 0x10, NULL), DDC_ERR_BUSY);
  const uint8_t zeros[11] = {0};
  CHECK_EQ(ddc_parse_vcp_reply(zeros, sizeof zeros, 0x10, NULL), DDC_ERR_FORMAT);
  CHECK_EQ(ddc_parse_vcp_reply(REAL_BRIGHTNESS, 5, 0x10, NULL), DDC_ERR_FORMAT);
}

TEST(parses_unsupported_reply) {
  uint8_t r[11] = {0x6E, 0x88, 0x02, 0x01, 0x99, 0x00, 0x00, 0x00, 0x00, 0x00, 0};
  r[10] = ddc_xor(0x50, r, 10);
  CHECK_EQ(ddc_parse_vcp_reply(r, sizeof r, 0x99, NULL), DDC_ERR_UNSUPPORTED);
}

/* First capabilities fragment captured from the DELL U3425WE (26 data bytes). */
static const uint8_t REAL_CAPS0[32] = {0x6E, 0x9D, 0xE3, 0x00, 0x00, 0x28, 0x70, 0x72, 0x6F, 0x74, 0x28,
                                       0x6D, 0x6F, 0x6E, 0x69, 0x74, 0x6F, 0x72, 0x29, 0x74, 0x79, 0x70,
                                       0x65, 0x28, 0x4C, 0x43, 0x44, 0x29, 0x6D, 0x6F, 0x64, 0x28};

TEST(parses_real_caps_fragment) {
  const uint8_t *data = NULL;
  size_t len = 0;
  CHECK_EQ(ddc_parse_caps_reply(REAL_CAPS0, sizeof REAL_CAPS0, 0, &data, &len), DDC_OK);
  CHECK_EQ(len, 26);
  CHECK(data && memcmp(data, "(prot(monitor)type(LCD)mod", 26) == 0);
  CHECK_EQ(ddc_parse_caps_reply(REAL_CAPS0, sizeof REAL_CAPS0, 26, &data, &len), DDC_ERR_MISMATCH);
}

/* ---- operations against the mock monitor ---- */

TEST(gets_and_sets_values) {
  mock_monitor m;
  mock_monitor_init_u3425we(&m);
  ddc_transport t = mock_monitor_transport(&m);
  ddc_vcp_value v;
  CHECK_EQ(ddc_get_vcp(&t, &DDC_FAST_TIMING, 0x10, &v), DDC_OK);
  CHECK_EQ(v.current, 60);
  CHECK_EQ(ddc_set_vcp(&t, &DDC_FAST_TIMING, 0x10, 35), DDC_OK);
  CHECK_EQ(ddc_get_vcp(&t, &DDC_FAST_TIMING, 0x10, &v), DDC_OK);
  CHECK_EQ(v.current, 35);
  CHECK_EQ(ddc_set_vcp(&t, &DDC_FAST_TIMING, 0xDC, 0x03), DDC_OK);
  CHECK_EQ(ddc_get_vcp(&t, &DDC_FAST_TIMING, 0xDC, &v), DDC_OK);
  CHECK_EQ(v.current, 3);
}

TEST(models_dell_linked_presets) {
  mock_monitor m;
  mock_monitor_init_u3425we(&m);
  ddc_transport t = mock_monitor_transport(&m);
  ddc_vcp_value v;
  ddc_set_vcp(&t, &DDC_FAST_TIMING, 0xDC, 0x05); /* Game mode */
  ddc_get_vcp(&t, &DDC_FAST_TIMING, 0x14, &v);
  CHECK_EQ(v.current, 0x0C);
  ddc_set_vcp(&t, &DDC_FAST_TIMING, 0xDC, 0x00); /* back to Standard: previous preset returns */
  ddc_get_vcp(&t, &DDC_FAST_TIMING, 0x14, &v);
  CHECK_EQ(v.current, 0x05);
  ddc_set_vcp(&t, &DDC_FAST_TIMING, 0xDC, 0x03);
  ddc_set_vcp(&t, &DDC_FAST_TIMING, 0x14, 0x04); /* a colour preset leaves Movie mode */
  ddc_get_vcp(&t, &DDC_FAST_TIMING, 0xDC, &v);
  CHECK_EQ(v.current, 0);
  ddc_get_vcp(&t, &DDC_FAST_TIMING, 0x14, &v);
  CHECK_EQ(v.current, 0x04);
}

TEST(clamps_and_respects_read_only) {
  mock_monitor m;
  mock_monitor_init_u3425we(&m);
  ddc_transport t = mock_monitor_transport(&m);
  ddc_vcp_value v;
  ddc_set_vcp(&t, &DDC_FAST_TIMING, 0x10, 500);
  ddc_get_vcp(&t, &DDC_FAST_TIMING, 0x10, &v);
  CHECK_EQ(v.current, 100);
  ddc_set_vcp(&t, &DDC_FAST_TIMING, 0xDF, 1);
  ddc_get_vcp(&t, &DDC_FAST_TIMING, 0xDF, &v);
  CHECK_EQ(v.current, 513);
}

TEST(reports_unsupported_without_retrying) {
  mock_monitor m;
  mock_monitor_init_u3425we(&m);
  ddc_transport t = mock_monitor_transport(&m);
  CHECK_EQ(ddc_get_vcp(&t, &DDC_FAST_TIMING, 0x99, NULL), DDC_ERR_UNSUPPORTED);
  CHECK_EQ(m.reads, 1);
}

TEST(retries_corrupt_and_busy_replies) {
  mock_monitor m;
  mock_monitor_init_u3425we(&m);
  ddc_transport t = mock_monitor_transport(&m);
  ddc_vcp_value v;
  m.corrupt_next_reads = 2;
  m.busy_next_reads = 1;
  CHECK_EQ(ddc_get_vcp(&t, &DDC_FAST_TIMING, 0x12, &v), DDC_OK);
  CHECK_EQ(v.current, 75);
  CHECK_EQ(m.reads, 4);
}

TEST(gives_up_after_retries) {
  mock_monitor m;
  mock_monitor_init_u3425we(&m);
  ddc_transport t = mock_monitor_transport(&m);
  m.corrupt_next_reads = 100;
  CHECK(ddc_get_vcp(&t, &DDC_FAST_TIMING, 0x10, NULL) != DDC_OK);
  CHECK_EQ(m.reads, DDC_FAST_TIMING.retries + 1);
  m.corrupt_next_reads = 0;
  m.fail_next_writes = 100;
  CHECK_EQ(ddc_set_vcp(&t, &DDC_FAST_TIMING, 0x10, 10), DDC_ERR_IO);
}

TEST(display_without_ddc_fails_cleanly) {
  mock_monitor m;
  mock_monitor_init_no_ddc(&m);
  ddc_transport t = mock_monitor_transport(&m);
  ddc_status s = ddc_get_vcp(&t, &DDC_FAST_TIMING, 0x10, NULL);
  CHECK(s != DDC_OK && s != DDC_ERR_UNSUPPORTED);
  char buf[64];
  CHECK(ddc_read_caps(&t, &DDC_FAST_TIMING, buf, sizeof buf, NULL) != DDC_OK);
}

TEST(reads_full_capabilities_in_fragments) {
  mock_monitor m;
  mock_monitor_init_u3425we(&m);
  ddc_transport t = mock_monitor_transport(&m);
  char buf[2048];
  size_t len = 0;
  m.corrupt_next_reads = 1; /* first fragment needs a retry */
  CHECK_EQ(ddc_read_caps(&t, &DDC_FAST_TIMING, buf, sizeof buf, &len), DDC_OK);
  CHECK_EQ(len, strlen(m.caps));
  CHECK(strcmp(buf, m.caps) == 0);
  CHECK(strstr(buf, "model(U3425WE)") != NULL);
}

TEST(caps_truncates_to_buffer) {
  mock_monitor m;
  mock_monitor_init_u3425we(&m);
  ddc_transport t = mock_monitor_transport(&m);
  char buf[40];
  size_t len = 0;
  CHECK_EQ(ddc_read_caps(&t, &DDC_FAST_TIMING, buf, sizeof buf, &len), DDC_OK);
  CHECK_EQ(len, 39);
  CHECK(strncmp(buf, m.caps, 39) == 0);
}

TEST(default_timing_waits_between_steps) {
  mock_monitor m;
  mock_monitor_init_u3425we(&m);
  ddc_transport t = mock_monitor_transport(&m);
  ddc_get_vcp(&t, &DDC_DEFAULT_TIMING, 0x10, NULL);
  /* two write cycles of 10 ms each, then 50 ms before reading */
  CHECK_EQ(m.slept_us, 70000);
  CHECK_EQ(m.writes, 2);
  m.slept_us = 0;
  ddc_set_vcp(&t, &DDC_DEFAULT_TIMING, 0x10, 40);
  CHECK_EQ(m.slept_us, 60000);
}

int main(void) {
  RUN(builds_get_vcp_packet);
  RUN(builds_set_vcp_packet);
  RUN(builds_caps_request);
  RUN(rejects_too_small_buffer);
  RUN(parses_real_vcp_reply);
  RUN(detects_bad_replies);
  RUN(parses_unsupported_reply);
  RUN(parses_real_caps_fragment);
  RUN(gets_and_sets_values);
  RUN(models_dell_linked_presets);
  RUN(clamps_and_respects_read_only);
  RUN(reports_unsupported_without_retrying);
  RUN(retries_corrupt_and_busy_replies);
  RUN(gives_up_after_retries);
  RUN(display_without_ddc_fails_cleanly);
  RUN(reads_full_capabilities_in_fragments);
  RUN(caps_truncates_to_buffer);
  RUN(default_timing_waits_between_steps);
  printf("\n%d checks passed, %d failed\n", g_passed, g_failed);
  return g_failed ? 1 : 0;
}
