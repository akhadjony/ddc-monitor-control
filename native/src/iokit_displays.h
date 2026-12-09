/*
 * Finds external displays on Apple Silicon and opens their DDC/CI channel
 * (the private IOAVService I2C API used by DCPAVServiceProxy).
 */
#ifndef IOKIT_DISPLAYS_H
#define IOKIT_DISPLAYS_H

#include "ddc.h"

typedef struct {
  char name[64];
  char vendor[8];
  unsigned product_id;
  unsigned serial;
  char serial_text[32];
  int year;
  char key[96]; /* stable identifier: VENDOR-PRODUCT-SERIAL */
  void *av;     /* IOAVServiceRef, owned */
} ddc_display_info;

int ddc_enumerate_displays(ddc_display_info *out, int max);
void ddc_release_display(ddc_display_info *d);
ddc_transport iokit_transport(ddc_display_info *d);

#endif
