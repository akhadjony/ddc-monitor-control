/* Finds monitors through /sys/class/drm without touching hardware. File access is injected
 * so the logic is unit-tested on every OS with a fake sysfs. */
#ifndef LINUX_DISCOVERY_H
#define LINUX_DISCOVERY_H

#include <stddef.h>
#include <stdint.h>

#define LINUX_MAX_CONNECTORS 16
#define LINUX_MAX_BUSES 64

typedef struct {
  /* Fill names[] with entry names in `path` (no "." or ".."); return count or -1. */
  int (*list_dir)(void *ctx, const char *path, char names[][64], int max);
  /* Read up to cap bytes of a file; return bytes read or -1. */
  long (*read_file)(void *ctx, const char *path, uint8_t *buf, size_t cap);
  /* Copy the basename of a symlink's target into out; return 0 or -1. */
  int (*read_link_base)(void *ctx, const char *path, char *out, size_t cap);
  /* 1 if path exists. */
  int (*exists)(void *ctx, const char *path);
  void *ctx;
} linux_fs;

typedef struct {
  char name[64];        /* connector without "cardX-", e.g. "DP-1" */
  int bus;              /* I2C bus number, -1 if not found in sysfs */
  uint8_t edid[256];
  size_t edid_len;      /* 0 if the connector exposes no EDID */
} linux_connector;

/* Connected, external connectors under <sysfs_root>/class/drm, sorted by name.
 * Skips eDP-*, LVDS-* and DSI-* (built-in panels). Returns count. */
int linux_list_connectors(const linux_fs *fs, const char *sysfs_root, linux_connector *out, int max);

/* 1 if an adapter name from /sys/bus/i2c/devices/i2c-N/name is never a display bus. */
int linux_bus_name_ignored(const char *name);

/* Bus numbers under <sysfs_root>/bus/i2c/devices whose names are not ignored, ascending. */
int linux_candidate_buses(const linux_fs *fs, const char *sysfs_root, int *buses, int max);

#endif
