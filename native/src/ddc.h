/*
 * High-level DDC/CI operations over an abstract byte transport
 * (real IOAVService I2C, or the software mock monitor in tests).
 */
#ifndef DDC_H
#define DDC_H

#include "ddc_proto.h"

typedef struct {
  int (*write)(void *ctx, const uint8_t *pkt, size_t n); /* 0 on success */
  int (*read)(void *ctx, uint8_t *buf, size_t n);        /* 0 on success */
  void (*sleep_us)(void *ctx, unsigned us);
  void *ctx;
} ddc_transport;

typedef struct {
  unsigned write_cycles;   /* times each read request is written (some displays drop the first) */
  unsigned write_delay_us; /* pause before each write */
  unsigned read_delay_us;  /* pause between request and reading the reply */
  unsigned set_delay_us;   /* pause after a Set VCP so the display can apply it */
  unsigned retries;        /* extra attempts after a failed transfer */
  unsigned retry_delay_us;
} ddc_timing;

extern const ddc_timing DDC_DEFAULT_TIMING;
extern const ddc_timing DDC_FAST_TIMING; /* no sleeping; for the mock monitor */

ddc_status ddc_get_vcp(const ddc_transport *t, const ddc_timing *tm, uint8_t code, ddc_vcp_value *out);
ddc_status ddc_set_vcp(const ddc_transport *t, const ddc_timing *tm, uint8_t code, uint16_t value);

/* Reads the full capabilities string into buf (NUL terminated). */
ddc_status ddc_read_caps(const ddc_transport *t, const ddc_timing *tm, char *buf, size_t cap,
                         size_t *out_len);

#endif
