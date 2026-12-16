#include "display.h"

#include <stdio.h>
#include <string.h>

static ddc_status get_vcp(ddc_display *d, uint8_t code, ddc_vcp_value *out) {
  return ddc_get_vcp(&d->transport, &d->timing, code, out);
}

static ddc_status set_vcp(ddc_display *d, uint8_t code, uint16_t value) {
  return ddc_set_vcp(&d->transport, &d->timing, code, value);
}

static ddc_status read_caps(ddc_display *d, char *buf, size_t cap, size_t *len) {
  return ddc_read_caps(&d->transport, &d->timing, buf, cap, len);
}

const ddc_display_ops DDC_RAW_DISPLAY_OPS = {get_vcp, set_vcp, read_caps, NULL};

void ddc_display_make_key(ddc_display_info *info, int port_index) {
  const char *vendor = info->vendor[0] ? info->vendor : "UNK";
  if (info->serial)
    snprintf(info->key, sizeof info->key, "%s-%u-%u", vendor, info->product_id, info->serial);
  else
    snprintf(info->key, sizeof info->key, "%s-%u-port%d", vendor, info->product_id, port_index);
}

void ddc_display_release(ddc_display *d) {
  if (d->ops && d->ops->release) d->ops->release(d);
  memset(d, 0, sizeof *d);
}
