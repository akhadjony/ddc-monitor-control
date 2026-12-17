/* One connected monitor, whatever the platform, and the backend each OS provides. */
#ifndef DISPLAY_H
#define DISPLAY_H

#include "ddc.h"

#define DDC_MAX_DISPLAYS 8

typedef struct {
  char name[64];
  char vendor[8];        /* 3-letter PNP id such as "DEL" ("UNK" if unknown) */
  unsigned product_id;
  unsigned serial;
  char serial_text[32];
  int year;
  char key[96];          /* VENDOR-PRODUCT-SERIAL, or VENDOR-PRODUCT-portN when serial is 0 */
  char issue[32];        /* "" or a setup problem code (I2C_PERMISSION, ...) */
} ddc_display_info;

typedef struct ddc_display ddc_display;

typedef struct {
  ddc_status (*get_vcp)(ddc_display *d, uint8_t code, ddc_vcp_value *out);
  ddc_status (*set_vcp)(ddc_display *d, uint8_t code, uint16_t value);
  ddc_status (*read_caps)(ddc_display *d, char *buf, size_t cap, size_t *out_len);
  void (*release)(ddc_display *d); /* may be NULL */
} ddc_display_ops;

struct ddc_display {
  ddc_display_info info;
  const ddc_display_ops *ops;  /* NULL when info.issue is set */
  ddc_transport transport;     /* used by DDC_RAW_DISPLAY_OPS */
  ddc_timing timing;           /* used by DDC_RAW_DISPLAY_OPS */
  void *impl;                  /* backend-owned handle */
};

/* Runs the DDC/CI wire protocol (ddc.c) over d->transport with d->timing. */
extern const ddc_display_ops DDC_RAW_DISPLAY_OPS;

/* Sets info->key from vendor/product/serial; uses port_index when serial is 0. Empty vendor -> "UNK". */
void ddc_display_make_key(ddc_display_info *info, int port_index);
/* Calls ops->release if any, then zeroes *d. */
void ddc_display_release(ddc_display *d);

/* Implemented once per OS in platform_<os>.c. */
const char *ddc_platform_name(void);                  /* "macos" | "linux" | "windows" */
int ddc_platform_enumerate(ddc_display *out, int max); /* number filled, 0..max */

#endif
