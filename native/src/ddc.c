#include "ddc.h"

#include <string.h>

const ddc_timing DDC_DEFAULT_TIMING = {
    .write_cycles = 2,
    .write_delay_us = 10000,
    .read_delay_us = 50000,
    .set_delay_us = 50000,
    .retries = 4,
    .retry_delay_us = 20000,
};

const ddc_timing DDC_FAST_TIMING = {
    .write_cycles = 1,
    .write_delay_us = 0,
    .read_delay_us = 0,
    .set_delay_us = 0,
    .retries = 4,
    .retry_delay_us = 0,
};

static void pause_us(const ddc_transport *t, unsigned us) {
  if (us && t->sleep_us) t->sleep_us(t->ctx, us);
}

static int send_packet(const ddc_transport *t, const ddc_timing *tm, const uint8_t *pkt, size_t n,
                       unsigned cycles) {
  int ok = 0;
  if (cycles == 0) cycles = 1;
  for (unsigned i = 0; i < cycles; i++) {
    pause_us(t, tm->write_delay_us);
    if (t->write(t->ctx, pkt, n) == 0) ok = 1;
  }
  return ok ? 0 : -1;
}

/* Sends a request and reads `reply_len` bytes back, retrying on failure. `parse` decides success. */
typedef ddc_status (*reply_parser)(const uint8_t *r, size_t n, void *arg);

static ddc_status transact(const ddc_transport *t, const ddc_timing *tm, const uint8_t *pkt, size_t n,
                           uint8_t *reply, size_t reply_len, reply_parser parse, void *arg) {
  ddc_status last = DDC_ERR_IO;
  for (unsigned attempt = 0; attempt <= tm->retries; attempt++) {
    if (attempt) pause_us(t, tm->retry_delay_us);
    if (send_packet(t, tm, pkt, n, tm->write_cycles) != 0) {
      last = DDC_ERR_IO;
      continue;
    }
    pause_us(t, tm->read_delay_us);
    memset(reply, 0, reply_len);
    if (t->read(t->ctx, reply, reply_len) != 0) {
      last = DDC_ERR_IO;
      continue;
    }
    ddc_status s = parse(reply, reply_len, arg);
    /* A well-formed "unsupported" answer is final; retrying will not change it. */
    if (s == DDC_OK || s == DDC_ERR_UNSUPPORTED) return s;
    last = s;
  }
  return last;
}

typedef struct {
  uint8_t code;
  ddc_vcp_value *out;
} vcp_arg;

static ddc_status parse_vcp(const uint8_t *r, size_t n, void *arg) {
  vcp_arg *a = arg;
  return ddc_parse_vcp_reply(r, n, a->code, a->out);
}

ddc_status ddc_get_vcp(const ddc_transport *t, const ddc_timing *tm, uint8_t code, ddc_vcp_value *out) {
  if (!t || !tm) return DDC_ERR_ARG;
  uint8_t pkt[DDC_MAX_PACKET];
  size_t n = ddc_build_get_vcp(code, pkt, sizeof pkt);
  uint8_t reply[DDC_VCP_REPLY_LEN];
  ddc_vcp_value tmp;
  vcp_arg a = {code, out ? out : &tmp};
  return transact(t, tm, pkt, n, reply, sizeof reply, parse_vcp, &a);
}

ddc_status ddc_set_vcp(const ddc_transport *t, const ddc_timing *tm, uint8_t code, uint16_t value) {
  if (!t || !tm) return DDC_ERR_ARG;
  uint8_t pkt[DDC_MAX_PACKET];
  size_t n = ddc_build_set_vcp(code, value, pkt, sizeof pkt);
  for (unsigned attempt = 0; attempt <= tm->retries; attempt++) {
    if (attempt) pause_us(t, tm->retry_delay_us);
    /* Written once: Set VCP has no reply, and a duplicate write would only repeat the same value. */
    if (send_packet(t, tm, pkt, n, 1) == 0) {
      pause_us(t, tm->set_delay_us);
      return DDC_OK;
    }
  }
  return DDC_ERR_IO;
}

typedef struct {
  uint16_t offset;
  const uint8_t *data;
  size_t len;
} caps_arg;

static ddc_status parse_caps(const uint8_t *r, size_t n, void *arg) {
  caps_arg *a = arg;
  return ddc_parse_caps_reply(r, n, a->offset, &a->data, &a->len);
}

ddc_status ddc_read_caps(const ddc_transport *t, const ddc_timing *tm, char *buf, size_t cap,
                         size_t *out_len) {
  if (!t || !tm || !buf || cap < 2) return DDC_ERR_ARG;
  size_t off = 0;
  buf[0] = '\0';
  for (unsigned fragments = 0; fragments < 256 && off + 1 < cap; fragments++) {
    uint8_t pkt[DDC_MAX_PACKET];
    size_t n = ddc_build_caps_request((uint16_t)off, pkt, sizeof pkt);
    uint8_t reply[DDC_CAPS_READ_LEN];
    caps_arg a = {(uint16_t)off, NULL, 0};
    ddc_status s = transact(t, tm, pkt, n, reply, sizeof reply, parse_caps, &a);
    if (s != DDC_OK) return s; /* a partial capabilities string is not trustworthy */
    if (a.len == 0) break;
    size_t take = a.len;
    if (take > cap - 1 - off) take = cap - 1 - off;
    memcpy(buf + off, a.data, take);
    off += take;
    if (memchr(a.data, 0, a.len)) break; /* some displays terminate with NUL */
  }
  buf[off] = '\0';
  size_t len = strlen(buf);
  if (out_len) *out_len = len;
  return len > 0 ? DDC_OK : DDC_ERR_FORMAT;
}
