/* DDC/CI over Linux /dev/i2c-N. Pure C over injected system calls (linux_io), so it builds
 * and is tested on every OS; platform_linux.c supplies the real ones.
 *
 * Safety rules, enforced here and asserted by tests/test_linux.c:
 *  - Nothing goes to 0x37 (not even selecting the address) on a bus unless a valid EDID
 *    (header and checksum) was just read from 0x50 on that same open handle.
 *  - The only write to 0x50 is the single 0x00 offset byte in linux_read_edid.
 *  - No other address is ever selected. */
#include "linux_i2c.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "edid.h"

#define EDID_ADDR 0x50
#define EDID_BLOCK 128
#define PATH_CAP 512

/* linux_read_edid's result when a kernel driver holds 0x50 (EBUSY). */
#define EDID_BUSY (-2)

typedef struct {
  linux_io io;
  int handle;
} lx_bus;

int linux_read_edid(const linux_io *io, int handle, uint8_t out[128]) {
  static const uint8_t offset = 0x00;
  int busy = 0;
  if (!io || !out) return -1;
  memset(out, 0, EDID_BLOCK);
  if (io->set_address(io->ctx, handle, EDID_ADDR, &busy) != 0) return busy ? EDID_BUSY : -1;
  if (io->write(io->ctx, handle, &offset, 1) != 0) return -1;
  if (io->read(io->ctx, handle, out, EDID_BLOCK) != 0) return -1;
  edid_info info;
  return edid_parse(out, EDID_BLOCK, &info) == 0 ? 0 : -1;
}

/* ---- transport over an open handle (address already 0x37) ---- */

static int lx_write(void *ctx, const uint8_t *pkt, size_t n) {
  lx_bus *b = ctx;
  uint8_t buf[1 + DDC_MAX_PACKET];
  if (n > DDC_MAX_PACKET) return -1;
  buf[0] = DDC_HOST_ADDR; /* macOS passes 0x51 as the "data address"; /dev/i2c needs it inline */
  if (n) memcpy(buf + 1, pkt, n);
  return b->io.write(b->io.ctx, b->handle, buf, n + 1);
}

static int lx_read(void *ctx, uint8_t *buf, size_t n) {
  lx_bus *b = ctx;
  return b->io.read(b->io.ctx, b->handle, buf, n);
}

static void lx_sleep(void *ctx, unsigned us) {
  lx_bus *b = ctx;
  if (b->io.sleep_us) b->io.sleep_us(b->io.ctx, us);
}

static void lx_release(ddc_display *d) {
  lx_bus *b = d->impl;
  if (!b) return;
  b->io.close_bus(b->io.ctx, b->handle);
  free(b);
  d->impl = NULL;
}

/* ---- enumeration ---- */

/* 1 if <root>/class/drm has any card<digits>-<name> entry, whatever its status, or so many
 * entries that the listing may be cut off: the blind fallback scan only runs when DRM is
 * known to be absent, never on a guess. */
static int has_drm_connectors(const linux_fs *fs, const char *root) {
  enum { MAX_NAMES = 128 };
  char path[PATH_CAP], names[MAX_NAMES][64];
  int len = snprintf(path, sizeof path, "%s/class/drm", root);
  if (len < 0 || (size_t)len >= sizeof path) return 0;
  int n = fs->list_dir(fs->ctx, path, names, MAX_NAMES);
  if (n >= MAX_NAMES) return 1;
  for (int i = 0; i < n; i++) {
    const char *p = names[i];
    if (strncmp(p, "card", 4) != 0) continue;
    p += 4;
    if (*p < '0' || *p > '9') continue;
    while (*p >= '0' && *p <= '9') p++;
    if (p[0] == '-' && p[1] != '\0') return 1;
  }
  return 0;
}

typedef enum { CAND_UNREAD, CAND_VALID, CAND_INVALID, CAND_MISSING, CAND_DENIED } cand_state;

typedef struct {
  int bus;
  cand_state state;
  int used;
  uint8_t edid[EDID_BLOCK];
} candidate;

/* Reads a candidate bus's EDID once: 0x50 only, then closes it. */
static void probe(const linux_io *io, candidate *c) {
  if (c->state != CAND_UNREAD) return;
  int h = -1;
  linux_open_result r = io->open_bus(io->ctx, c->bus, &h);
  if (r == LINUX_OPEN_MISSING) c->state = CAND_MISSING;
  else if (r == LINUX_OPEN_DENIED) c->state = CAND_DENIED;
  else if (r != LINUX_OPEN_OK) c->state = CAND_INVALID;
  else {
    c->state = linux_read_edid(io, h, c->edid) == 0 ? CAND_VALID : CAND_INVALID;
    io->close_bus(io->ctx, h);
  }
}

/* The first unused candidate whose EDID equals the connector's, or -1 with *issue set:
 * I2C_PERMISSION / I2C_DEV_MISSING when candidates could not be opened, else NO_I2C_BUS. */
static int match_bus(const linux_io *io, const linux_connector *c, candidate *cands, int n,
                     const char **issue) {
  int denied = 0, missing = 0;
  if (c->edid_len >= EDID_BLOCK) {
    for (int i = 0; i < n; i++) {
      if (cands[i].used) continue;
      probe(io, &cands[i]);
      if (cands[i].state == CAND_VALID && memcmp(cands[i].edid, c->edid, EDID_BLOCK) == 0) {
        cands[i].used = 1;
        return cands[i].bus;
      }
      denied |= cands[i].state == CAND_DENIED;
      missing |= cands[i].state == CAND_MISSING;
    }
  }
  *issue = denied ? "I2C_PERMISSION" : missing ? "I2C_DEV_MISSING" : "NO_I2C_BUS";
  return -1;
}

/* Opens the bus, checks for a valid EDID at 0x50 and only then selects 0x37. Returns NULL
 * with *handle open, or an issue code with nothing left open. *edid_ok says whether edid
 * holds a valid EDID read from the bus. */
static const char *attach(const linux_io *io, int bus, int *handle, uint8_t edid[EDID_BLOCK],
                          int *edid_ok, const uint8_t *expected) {
  *edid_ok = 0;
  linux_open_result r = io->open_bus(io->ctx, bus, handle);
  if (r == LINUX_OPEN_MISSING) return "I2C_DEV_MISSING";
  if (r == LINUX_OPEN_DENIED) return "I2C_PERMISSION";
  if (r != LINUX_OPEN_OK) return "NO_I2C_BUS";

  const char *issue = NULL;
  int e = linux_read_edid(io, *handle, edid);
  if (e == EDID_BUSY) issue = "I2C_BUSY";
  else if (e != 0) issue = "NO_I2C_BUS"; /* not a monitor we can vouch for: leave 0x37 alone */
  /* A hotplug can change the monitor between discovery and opening the bus. */
  else if (expected && memcmp(expected, edid, EDID_BLOCK) != 0) issue = "NO_I2C_BUS";
  else {
    *edid_ok = 1;
    int busy = 0;
    if (io->set_address(io->ctx, *handle, DDC_I2C_ADDR, &busy) != 0)
      issue = busy ? "I2C_BUSY" : "NO_I2C_BUS";
  }
  if (issue) io->close_bus(io->ctx, *handle);
  return issue;
}

static void fill_info(ddc_display_info *info, const uint8_t *edid, int position) {
  memset(info, 0, sizeof *info);
  edid_info e;
  if (edid && edid_parse(edid, EDID_BLOCK, &e) == 0) {
    snprintf(info->name, sizeof info->name, "%s", e.name);
    snprintf(info->vendor, sizeof info->vendor, "%s", e.vendor);
    snprintf(info->serial_text, sizeof info->serial_text, "%s", e.serial_text);
    info->product_id = e.product_id;
    info->serial = e.serial;
    info->year = e.year;
  }
  if (!info->name[0]) snprintf(info->name, sizeof info->name, "External display %d", position + 1);
  ddc_display_make_key(info, position);
}

/* Adds one display to out[*count]: identity from sysfs_edid when valid, else from the bus. */
static void add_display(const linux_io *io, const ddc_display_ops *ops, int bus,
                        const char *issue, const uint8_t *sysfs_edid, ddc_display *out, int *count) {
  uint8_t bus_edid[EDID_BLOCK];
  int edid_ok = 0, handle = -1;

  edid_info check;
  const uint8_t *identity = NULL;
  if (sysfs_edid && edid_parse(sysfs_edid, EDID_BLOCK, &check) == 0) identity = sysfs_edid;
  if (!issue) issue = attach(io, bus, &handle, bus_edid, &edid_ok, identity);
  if (!identity && edid_ok) identity = bus_edid;

  ddc_display *d = &out[*count];
  memset(d, 0, sizeof *d);
  if (!issue) {
    lx_bus *b = malloc(sizeof *b);
    if (!b) {
      io->close_bus(io->ctx, handle);
      return;
    }
    b->io = *io;
    b->handle = handle;
    d->ops = ops;
    d->timing = DDC_DEFAULT_TIMING;
    d->transport = (ddc_transport){lx_write, lx_read, lx_sleep, b};
    d->impl = b;
  }
  fill_info(&d->info, identity, *count);
  if (issue) snprintf(d->info.issue, sizeof d->info.issue, "%s", issue);
  (*count)++;
}

int linux_enumerate_with(const linux_fs *fs, const linux_io *io, const char *sysfs_root,
                         ddc_display *out, int max) {
  /* The raw DDC/CI protocol, plus a release that closes the bus. */
  static ddc_display_ops ops;
  ops = DDC_RAW_DISPLAY_OPS;
  ops.release = lx_release;
  if (!fs || !io || !sysfs_root || !out || max <= 0) return 0;

  linux_connector conns[LINUX_MAX_CONNECTORS];
  int nconn = linux_list_connectors(fs, sysfs_root, conns, LINUX_MAX_CONNECTORS);
  int drm = nconn > 0 || has_drm_connectors(fs, sysfs_root);

  int need_candidates = !drm;
  for (int i = 0; i < nconn && i < max; i++) need_candidates |= conns[i].bus < 0;

  candidate cands[LINUX_MAX_BUSES];
  int ncand = 0;
  if (need_candidates) {
    int buses[LINUX_MAX_BUSES];
    ncand = linux_candidate_buses(fs, sysfs_root, buses, LINUX_MAX_BUSES);
    for (int i = 0; i < ncand; i++) {
      cands[i] = (candidate){.bus = buses[i], .state = CAND_UNREAD};
      /* A bus that sysfs gives to a connector belongs to that connector alone. */
      for (int k = 0; k < nconn; k++) cands[i].used |= conns[k].bus == buses[i];
    }
  }

  int count = 0;
  if (!drm) {
    /* No DRM connectors (e.g. NVIDIA proprietary without modesetting): every candidate bus
     * that answers with a valid EDID at 0x50 is a monitor. */
    for (int i = 0; i < ncand && count < max; i++) {
      probe(io, &cands[i]);
      if (cands[i].state == CAND_VALID) add_display(io, &ops, cands[i].bus, NULL, NULL, out, &count);
    }
    return count;
  }

  for (int i = 0; i < nconn && count < max; i++) {
    const linux_connector *c = &conns[i];
    const char *issue = NULL;
    int bus = c->bus >= 0 ? c->bus : match_bus(io, c, cands, ncand, &issue);
    add_display(io, &ops, bus, issue, c->edid_len >= EDID_BLOCK ? c->edid : NULL, out, &count);
  }
  return count;
}
