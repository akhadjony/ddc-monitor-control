/*
 * A software DDC/CI display that speaks the same wire protocol as a real
 * monitor. Used by the C unit tests and by `ddc-host --mock`.
 */
#ifndef MOCK_MONITOR_H
#define MOCK_MONITOR_H

#include "ddc.h"

typedef struct {
  uint8_t supported;
  uint8_t read_only;
  uint8_t type;
  uint16_t max;
  uint16_t current;
} mock_vcp;

typedef struct {
  mock_vcp vcp[256];
  char caps[1024];
  size_t caps_fragment; /* data bytes per capabilities fragment (Dell uses 26) */
  int ddc_enabled;      /* 0 = display ignores DDC (reads return zeros) */
  /* Dell behaviour measured on a U3425WE: display mode (0xDC) and colour preset (0x14)
   * share one "Preset Mode". A non-standard display mode makes 0x14 read 0x0C; writing
   * 0x14 returns the display mode to Standard. */
  int linked_presets;
  uint16_t saved_color_preset;

  uint8_t reply[DDC_MAX_PACKET];
  size_t reply_len;

  /* fault injection */
  unsigned corrupt_next_reads;
  unsigned busy_next_reads;
  unsigned fail_next_writes;

  /* counters for assertions */
  unsigned writes, reads, sets;
  unsigned long slept_us;
} mock_monitor;

void mock_monitor_init_u3425we(mock_monitor *m);
void mock_monitor_init_no_ddc(mock_monitor *m);
ddc_transport mock_monitor_transport(mock_monitor *m);

#endif
