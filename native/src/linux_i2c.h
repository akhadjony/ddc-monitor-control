/* DDC/CI over Linux /dev/i2c-N, with the system calls injected for tests. */
#ifndef LINUX_I2C_H
#define LINUX_I2C_H

#include "display.h"
#include "linux_discovery.h"

typedef enum { LINUX_OPEN_OK = 0, LINUX_OPEN_MISSING, LINUX_OPEN_DENIED, LINUX_OPEN_ERROR } linux_open_result;

typedef struct {
  linux_open_result (*open_bus)(void *ctx, int bus, int *handle);
  /* 0, or -1 with *busy set to 1 when the address is claimed by a kernel driver (EBUSY). */
  int (*set_address)(void *ctx, int handle, uint8_t addr, int *busy);
  int (*write)(void *ctx, int handle, const uint8_t *buf, size_t n); /* 0 on full write */
  int (*read)(void *ctx, int handle, uint8_t *buf, size_t n);        /* 0 on full read */
  void (*close_bus)(void *ctx, int handle);
  void (*sleep_us)(void *ctx, unsigned us);
  void *ctx;
} linux_io;

/* Reads the 128-byte EDID base block at 0x50 (single 0x00 offset write, then read).
 * Returns 0 if it has a valid header and checksum. Leaves the address at 0x50. */
int linux_read_edid(const linux_io *io, int handle, uint8_t out[128]);

/* Lists monitors: connectors from sysfs (bus may be -1), then for connectors without a
 * bus, candidate buses whose EDID at 0x50 matches the connector's EDID bytes. If sysfs has
 * no DRM connectors at all (e.g. NVIDIA proprietary), every candidate bus with a valid EDID
 * becomes a monitor. Fills info from EDID (name falls back to "External display N"),
 * key via ddc_display_make_key (port index = position), sets issue codes:
 *   bus -1 after matching -> NO_I2C_BUS; open MISSING -> I2C_DEV_MISSING;
 *   open DENIED -> I2C_PERMISSION; set_address busy -> I2C_BUSY.
 * Displays without an issue get ops = &DDC_RAW_DISPLAY_OPS, timing = DDC_DEFAULT_TIMING
 * and a transport that prefixes 0x51 to every write (address 0x37). impl owns the handle;
 * the ops' release closes it. Returns count. Never sends anything to 0x37 on a bus whose
 * EDID at 0x50 was not valid. */
int linux_enumerate_with(const linux_fs *fs, const linux_io *io, const char *sysfs_root,
                         ddc_display *out, int max);

#endif
