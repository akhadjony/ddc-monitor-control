/* Linux monitor discovery through sysfs. Pure C over an injected linux_fs, so it builds and
 * is tested on every OS; platform_linux.c supplies the real file access. */
#include "linux_discovery.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#define PATH_CAP 512

/* out = a + "/" + b. Returns 0, or -1 if it does not fit (the path is then skipped). */
static int path_join(char *out, size_t cap, const char *a, const char *b) {
  int n = snprintf(out, cap, "%s/%s", a, b);
  return n >= 0 && (size_t)n < cap ? 0 : -1;
}

/* Parses "<prefix><digits>" exactly; returns the number or -1. */
static int parse_numbered(const char *name, const char *prefix) {
  size_t plen = strlen(prefix);
  if (strncmp(name, prefix, plen) != 0) return -1;
  const char *p = name + plen;
  if (!*p) return -1;
  long n = 0;
  for (; *p; p++) {
    if (!isdigit((unsigned char)*p)) return -1;
    n = n * 10 + (*p - '0');
    if (n > 1000000) return -1;
  }
  return (int)n;
}

/* "card<digits>-<rest>" -> pointer to <rest>, or NULL. */
static const char *connector_part(const char *entry) {
  if (strncmp(entry, "card", 4) != 0) return NULL;
  const char *p = entry + 4;
  if (!isdigit((unsigned char)*p)) return NULL;
  while (isdigit((unsigned char)*p)) p++;
  if (*p != '-' || p[1] == '\0') return NULL;
  return p + 1;
}

static int is_built_in(const char *conn) {
  return !strncmp(conn, "eDP-", 4) || !strncmp(conn, "LVDS-", 5) || !strncmp(conn, "DSI-", 4);
}

/* Reads a small text file into out with trailing whitespace removed. Returns 0 or -1. */
static int read_text(const linux_fs *fs, const char *path, char *out, size_t cap) {
  long n = fs->read_file(fs->ctx, path, (uint8_t *)out, cap - 1);
  if (n < 0) return -1;
  out[n] = '\0';
  size_t len = strlen(out); /* stops at an embedded NUL */
  while (len > 0 && isspace((unsigned char)out[len - 1])) out[--len] = '\0';
  return 0;
}

/* First child of dir named i2c-<digits>, or -1. */
static int i2c_child(const linux_fs *fs, const char *dir) {
  char names[64][64];
  int n = fs->list_dir(fs->ctx, dir, names, 64);
  for (int i = 0; i < n; i++) {
    int bus = parse_numbered(names[i], "i2c-");
    if (bus >= 0) return bus;
  }
  return -1;
}

static int find_bus(const linux_fs *fs, const char *conn_dir) {
  char path[PATH_CAP], base[64];

  /* 1. ddc -> .../i2c-N (HDMI, DVI and VGA on i915, amdgpu, nouveau) */
  if (path_join(path, sizeof path, conn_dir, "ddc") == 0 && fs->exists(fs->ctx, path) &&
      fs->read_link_base(fs->ctx, path, base, sizeof base) == 0) {
    int bus = parse_numbered(base, "i2c-");
    if (bus >= 0) return bus;
  }

  /* 2. an i2c-N child (DP-AUX) */
  int bus = i2c_child(fs, conn_dir);
  if (bus >= 0) return bus;

  /* 3. drm_dp_aux<k>/i2c-N */
  char names[64][64];
  int n = fs->list_dir(fs->ctx, conn_dir, names, 64);
  for (int i = 0; i < n; i++) {
    if (parse_numbered(names[i], "drm_dp_aux") < 0) continue;
    if (path_join(path, sizeof path, conn_dir, names[i]) != 0) continue;
    bus = i2c_child(fs, path);
    if (bus >= 0) return bus;
  }
  return -1;
}

int linux_list_connectors(const linux_fs *fs, const char *sysfs_root, linux_connector *out, int max) {
  if (!fs || !sysfs_root || !out || max <= 0) return 0;
  char drm[PATH_CAP];
  if (path_join(drm, sizeof drm, sysfs_root, "class/drm") != 0) return 0;

  char entries[128][64];
  int n = fs->list_dir(fs->ctx, drm, entries, 128);
  if (n <= 0) return 0;

  /* Sort entry names so cards and connectors come out in a stable order. */
  for (int i = 1; i < n; i++) {
    for (int j = i; j > 0 && strcmp(entries[j - 1], entries[j]) > 0; j--) {
      char tmp[64];
      memcpy(tmp, entries[j], sizeof tmp);
      memcpy(entries[j], entries[j - 1], sizeof tmp);
      memcpy(entries[j - 1], tmp, sizeof tmp);
    }
  }

  int count = 0;
  for (int i = 0; i < n && count < max; i++) {
    const char *conn = connector_part(entries[i]);
    if (!conn || is_built_in(conn) || strlen(conn) >= sizeof out->name) continue;

    char dir[PATH_CAP], path[PATH_CAP], status[32];
    if (path_join(dir, sizeof dir, drm, entries[i]) != 0 ||
        path_join(path, sizeof path, dir, "status") != 0 ||
        read_text(fs, path, status, sizeof status) != 0 || strcmp(status, "connected") != 0)
      continue;

    linux_connector *c = &out[count];
    memset(c, 0, sizeof *c);
    strcpy(c->name, conn);
    long len = path_join(path, sizeof path, dir, "edid") == 0
                   ? fs->read_file(fs->ctx, path, c->edid, sizeof c->edid)
                   : -1;
    c->edid_len = len > 0 ? (size_t)len : 0;
    c->bus = find_bus(fs, dir);
    count++;
  }

  /* By connector name; entries were already in order, so ties keep card order. */
  for (int i = 1; i < count; i++) {
    for (int j = i; j > 0 && strcmp(out[j - 1].name, out[j].name) > 0; j--) {
      linux_connector tmp = out[j];
      out[j] = out[j - 1];
      out[j - 1] = tmp;
    }
  }
  return count;
}

int linux_bus_name_ignored(const char *name) {
  static const char *const prefixes[] = {
      "SMBus", "Synopsys DesignWare", "i2c-designware", "AMDGPU SMU", "nvkm-",
      "Intel GPIO", "CCGx", "ELAN", "HID",
  };
  if (!name || !*name) return 1; /* an empty name cannot be vetted */
  for (size_t i = 0; i < sizeof prefixes / sizeof prefixes[0]; i++) {
    size_t len = strlen(prefixes[i]);
    size_t k = 0;
    while (k < len && name[k] &&
           tolower((unsigned char)name[k]) == tolower((unsigned char)prefixes[i][k]))
      k++;
    if (k == len) return 1;
  }
  return 0;
}

int linux_candidate_buses(const linux_fs *fs, const char *sysfs_root, int *buses, int max) {
  if (!fs || !sysfs_root || !buses || max <= 0) return 0;
  char dir[PATH_CAP];
  if (path_join(dir, sizeof dir, sysfs_root, "bus/i2c/devices") != 0) return 0;

  char entries[256][64];
  int n = fs->list_dir(fs->ctx, dir, entries, 256);
  int count = 0;
  for (int i = 0; i < n; i++) {
    int bus = parse_numbered(entries[i], "i2c-");
    if (bus < 0) continue;
    char adapter[PATH_CAP], path[PATH_CAP], name[128];
    /* An adapter without a readable name cannot be vetted, so it is left alone. */
    if (path_join(adapter, sizeof adapter, dir, entries[i]) != 0 ||
        path_join(path, sizeof path, adapter, "name") != 0 ||
        read_text(fs, path, name, sizeof name) != 0 || linux_bus_name_ignored(name))
      continue;

    /* Insert in ascending order; when full, keep the lowest numbers. */
    int pos = count;
    while (pos > 0 && buses[pos - 1] > bus) pos--;
    if (pos >= max) continue;
    int last = count < max ? count : max - 1;
    for (int j = last; j > pos; j--) buses[j] = buses[j - 1];
    buses[pos] = bus;
    if (count < max) count++;
  }
  return count;
}
