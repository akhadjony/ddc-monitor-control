/* Linux backend logic against a fake sysfs. Runs on every OS: no Linux headers. */
#include <stdlib.h>
#include <string.h>

#include "check.h"
#include "edid.h"
#include "fixtures/edid_u3425we_sanitized.h"
#include "linux_discovery.h"
#include "linux_i2c.h"
#include "mock_monitor.h"

/* ---- fake sysfs ------------------------------------------------------------------------ */

/* A file (content/len), a symlink (link) or, with neither, an empty directory marker.
 * Directories are implied by the paths below them. */
typedef struct {
  const char *path;
  const void *content;
  long len;
  const char *link;
} fs_entry;

#define TEXT(s) (s), (long)(sizeof(s) - 1)
#define MAX_TABLES 8

typedef struct {
  const fs_entry *tables[MAX_TABLES];
  int n;
} fake_fs;

#define FOR_EACH_ENTRY(f, e)                                     \
  for (int _t = 0; _t < (f)->n; _t++)                            \
    for (const fs_entry *e = (f)->tables[_t]; e->path; e++)

static const fs_entry *find_entry(const fake_fs *f, const char *path) {
  FOR_EACH_ENTRY(f, e) if (!strcmp(e->path, path)) return e;
  return NULL;
}

static int fake_list_dir(void *ctx, const char *path, char names[][64], int max) {
  const fake_fs *f = ctx;
  size_t plen = strlen(path);
  int count = 0, found = 0;
  FOR_EACH_ENTRY(f, e) {
    if (strncmp(e->path, path, plen) != 0) continue;
    if (e->path[plen] == '\0') {
      if (e->content || e->link) return -1; /* a file, not a directory */
      found = 1;
      continue;
    }
    if (e->path[plen] != '/') continue;
    found = 1;
    const char *child = e->path + plen + 1;
    size_t clen = strcspn(child, "/");
    if (clen == 0 || clen >= 64) continue;
    int dup = 0;
    for (int i = 0; i < count; i++)
      if (strlen(names[i]) == clen && !strncmp(names[i], child, clen)) dup = 1;
    if (dup || count >= max) continue;
    memcpy(names[count], child, clen);
    names[count][clen] = '\0';
    count++;
  }
  return found ? count : -1;
}

static long fake_read_file(void *ctx, const char *path, uint8_t *buf, size_t cap) {
  const fs_entry *e = find_entry(ctx, path);
  if (!e || !e->content) return -1;
  size_t n = (size_t)e->len < cap ? (size_t)e->len : cap;
  memcpy(buf, e->content, n);
  return (long)n;
}

static int fake_read_link_base(void *ctx, const char *path, char *out, size_t cap) {
  const fs_entry *e = find_entry(ctx, path);
  if (!e || !e->link) return -1;
  const char *base = strrchr(e->link, '/');
  base = base ? base + 1 : e->link;
  if (strlen(base) + 1 > cap) return -1;
  strcpy(out, base);
  return 0;
}

static int fake_exists(void *ctx, const char *path) {
  const fake_fs *f = ctx;
  size_t plen = strlen(path);
  FOR_EACH_ENTRY(f, e) {
    if (!strncmp(e->path, path, plen) && (e->path[plen] == '\0' || e->path[plen] == '/')) return 1;
  }
  return 0;
}

static linux_fs make_fs(fake_fs *f) {
  linux_fs fs = {fake_list_dir, fake_read_file, fake_read_link_base, fake_exists, f};
  return fs;
}

/* ---- sysfs fixtures ---------------------------------------------------------------------- */

static const fs_entry DRM_BASE[] = {
    {"/sys/class/drm/card0/dev", TEXT("226:0\n"), NULL},
    {"/sys/class/drm/card1/dev", TEXT("226:1\n"), NULL},
    {"/sys/class/drm/renderD128/dev", TEXT("226:128\n"), NULL},
    {"/sys/class/drm/version", TEXT("drm 1.1.0 20060810\n"), NULL},
    {NULL, NULL, 0, NULL},
};

/* DisplayPort: the DP-AUX I2C adapter is a child directory of the connector. */
static const fs_entry CONN_DP1[] = {
    {"/sys/class/drm/card0-DP-1/status", TEXT("connected\n"), NULL},
    {"/sys/class/drm/card0-DP-1/edid", EDID_U3425WE, 128, NULL},
    {"/sys/class/drm/card0-DP-1/i2c-7/name", TEXT("DPDDC-B\n"), NULL},
    {"/sys/class/drm/card0-DP-1/drm_dp_aux1/dev", TEXT("237:1\n"), NULL},
    {NULL, NULL, 0, NULL},
};

/* HDMI: the DDC bus is the `ddc` symlink. */
static const fs_entry CONN_HDMI1[] = {
    {"/sys/class/drm/card0-HDMI-A-1/status", TEXT("connected\n"), NULL},
    {"/sys/class/drm/card0-HDMI-A-1/edid", EDID_U3425WE, 128, NULL},
    {"/sys/class/drm/card0-HDMI-A-1/ddc", NULL, 0, "../../../0000:00:02.0/i2c-3"},
    {NULL, NULL, 0, NULL},
};

/* A laptop panel, connected, with a bus: must never be listed. */
static const fs_entry CONN_EDP1[] = {
    {"/sys/class/drm/card0-eDP-1/status", TEXT("connected\n"), NULL},
    {"/sys/class/drm/card0-eDP-1/edid", EDID_U3425WE, 128, NULL},
    {"/sys/class/drm/card0-eDP-1/i2c-1/name", TEXT("DPDDC-A\n"), NULL},
    {NULL, NULL, 0, NULL},
};

static const fs_entry CONN_DP2_OFF[] = {
    {"/sys/class/drm/card0-DP-2/status", TEXT("disconnected\n"), NULL},
    {"/sys/class/drm/card0-DP-2/edid", "", 0, NULL},
    {"/sys/class/drm/card0-DP-2/i2c-8/name", TEXT("DPDDC-C\n"), NULL},
    {NULL, NULL, 0, NULL},
};

/* NVIDIA-style: connected with an EDID but no bus anywhere in sysfs. */
static const fs_entry CONN_DP3_NOBUS[] = {
    {"/sys/class/drm/card1-DP-3/status", TEXT("connected\n"), NULL},
    {"/sys/class/drm/card1-DP-3/edid", EDID_U3425WE, 128, NULL},
    {"/sys/class/drm/card1-DP-3/enabled", TEXT("enabled\n"), NULL},
    {NULL, NULL, 0, NULL},
};

/* The bus sits under the connector's drm_dp_aux device. */
static const fs_entry CONN_DP4_AUX[] = {
    {"/sys/class/drm/card1-DP-4/status", TEXT("connected\n"), NULL},
    {"/sys/class/drm/card1-DP-4/edid", EDID_U3425WE, 128, NULL},
    {"/sys/class/drm/card1-DP-4/drm_dp_aux2/i2c-9/name", TEXT("AMDGPU DM aux hw bus 2\n"), NULL},
    {NULL, NULL, 0, NULL},
};

/* drm_dp_aux present, but no i2c child under it. */
static const fs_entry CONN_DP5_AUX_NOBUS[] = {
    {"/sys/class/drm/card1-DP-5/status", TEXT("connected\n"), NULL},
    {"/sys/class/drm/card1-DP-5/edid", EDID_U3425WE, 128, NULL},
    {"/sys/class/drm/card1-DP-5/drm_dp_aux3/dev", TEXT("237:3\n"), NULL},
    {NULL, NULL, 0, NULL},
};

static const fs_entry I2C_DEVICES[] = {
    {"/sys/bus/i2c/devices/i2c-0/name", TEXT("SMBus I801 adapter at efa0\n"), NULL},
    {"/sys/bus/i2c/devices/i2c-4/name", TEXT("NVIDIA i2c adapter 1 at 1:00.0\n"), NULL},
    {"/sys/bus/i2c/devices/i2c-12/name", TEXT("AMDGPU DM aux hw bus 2\n"), NULL},
    {"/sys/bus/i2c/devices/i2c-2/name", TEXT("Synopsys DesignWare I2C adapter\n"), NULL},
    {"/sys/bus/i2c/devices/i2c-13/name", TEXT("nvkm-0000:01:00.0-bus-0005\n"), NULL},
    {"/sys/bus/i2c/devices/i2c-14/new_device", TEXT(""), NULL}, /* no name file */
    {"/sys/bus/i2c/devices/0-0050/name", TEXT("ee1004\n"), NULL},  /* a client, not a bus */
    {NULL, NULL, 0, NULL},
};

/* ---- B1.1: discovery --------------------------------------------------------------------- */

static const linux_connector *by_name(const linux_connector *c, int n, const char *name) {
  for (int i = 0; i < n; i++)
    if (!strcmp(c[i].name, name)) return &c[i];
  return NULL;
}

TEST(lists_connected_external_connectors_sorted) {
  fake_fs f = {{DRM_BASE, CONN_HDMI1, CONN_DP3_NOBUS, CONN_EDP1, CONN_DP2_OFF, CONN_DP1}, 6};
  linux_fs fs = make_fs(&f);
  linux_connector c[LINUX_MAX_CONNECTORS];
  int n = linux_list_connectors(&fs, "/sys", c, LINUX_MAX_CONNECTORS);
  CHECK_EQ(n, 3);
  if (n != 3) return;
  CHECK_STR(c[0].name, "DP-1");
  CHECK_STR(c[1].name, "DP-3");
  CHECK_STR(c[2].name, "HDMI-A-1");

  const linux_connector *dp1 = by_name(c, n, "DP-1");
  CHECK_EQ(dp1->bus, 7);
  CHECK_EQ(dp1->edid_len, 128);
  CHECK(memcmp(dp1->edid, EDID_U3425WE, 128) == 0);

  CHECK_EQ(by_name(c, n, "HDMI-A-1")->bus, 3);
  CHECK_EQ(by_name(c, n, "HDMI-A-1")->edid_len, 128);
  CHECK_EQ(by_name(c, n, "DP-3")->bus, -1);
  CHECK(by_name(c, n, "eDP-1") == NULL);
  CHECK(by_name(c, n, "DP-2") == NULL);
}

TEST(finds_bus_under_drm_dp_aux) {
  fake_fs f = {{DRM_BASE, CONN_DP4_AUX, CONN_DP5_AUX_NOBUS}, 3};
  linux_fs fs = make_fs(&f);
  linux_connector c[LINUX_MAX_CONNECTORS];
  int n = linux_list_connectors(&fs, "/sys", c, LINUX_MAX_CONNECTORS);
  CHECK_EQ(n, 2);
  if (n != 2) return;
  CHECK_STR(c[0].name, "DP-4");
  CHECK_EQ(c[0].bus, 9);
  CHECK_STR(c[1].name, "DP-5");
  CHECK_EQ(c[1].bus, -1);
}

TEST(skips_built_in_panels) {
  static const fs_entry panels[] = {
      {"/sys/class/drm/card0-LVDS-1/status", TEXT("connected\n"), NULL},
      {"/sys/class/drm/card0-LVDS-1/edid", EDID_U3425WE, 128, NULL},
      {"/sys/class/drm/card0-DSI-1/status", TEXT("connected\n"), NULL},
      {"/sys/class/drm/card0-DSI-1/edid", EDID_U3425WE, 128, NULL},
      {NULL, NULL, 0, NULL},
  };
  fake_fs f = {{DRM_BASE, CONN_EDP1, panels}, 3};
  linux_fs fs = make_fs(&f);
  linux_connector c[LINUX_MAX_CONNECTORS];
  CHECK_EQ(linux_list_connectors(&fs, "/sys", c, LINUX_MAX_CONNECTORS), 0);
}

TEST(connector_without_edid_and_odd_names) {
  static const fs_entry odd[] = {
      /* connected, but the driver exposes no EDID */
      {"/sys/class/drm/card2-VGA-1/status", TEXT("connected\n"), NULL},
      {"/sys/class/drm/card2-VGA-1/ddc", NULL, 0, "../../i2c-5"},
      /* not card<digits>-<rest> */
      {"/sys/class/drm/cardX-DP-9/status", TEXT("connected\n"), NULL},
      {"/sys/class/drm/card-DP-9/status", TEXT("connected\n"), NULL},
      {"/sys/class/drm/card3-/status", TEXT("connected\n"), NULL},
      /* status without a newline still counts; "connectedx" does not */
      {"/sys/class/drm/card2-DVI-D-1/status", TEXT("connected"), NULL},
      {"/sys/class/drm/card2-DVI-D-2/status", TEXT("connectedx\n"), NULL},
      /* a ddc link that is not i2c-N falls through to the next lookup */
      {"/sys/class/drm/card2-HDMI-A-2/status", TEXT("connected\n"), NULL},
      {"/sys/class/drm/card2-HDMI-A-2/ddc", NULL, 0, "../../i2c-x"},
      {"/sys/class/drm/card2-HDMI-A-2/i2c-11/name", TEXT("i915 gmbus dpb\n"), NULL},
      {NULL, NULL, 0, NULL},
  };
  fake_fs f = {{odd}, 1};
  linux_fs fs = make_fs(&f);
  linux_connector c[LINUX_MAX_CONNECTORS];
  int n = linux_list_connectors(&fs, "/sys", c, LINUX_MAX_CONNECTORS);
  CHECK_EQ(n, 3);
  if (n != 3) return;
  CHECK_STR(c[0].name, "DVI-D-1");
  CHECK_EQ(c[0].bus, -1);
  CHECK_STR(c[1].name, "HDMI-A-2");
  CHECK_EQ(c[1].bus, 11);
  CHECK_STR(c[2].name, "VGA-1");
  CHECK_EQ(c[2].bus, 5);
  CHECK_EQ(c[2].edid_len, 0);
}

TEST(respects_max_and_missing_drm) {
  fake_fs f = {{DRM_BASE, CONN_HDMI1, CONN_DP3_NOBUS, CONN_DP1}, 4};
  linux_fs fs = make_fs(&f);
  linux_connector c[2];
  CHECK_EQ(linux_list_connectors(&fs, "/sys", c, 2), 2);
  CHECK_EQ(linux_list_connectors(&fs, "/sys", c, 0), 0);

  fake_fs empty = {{I2C_DEVICES}, 1}; /* no /sys/class/drm at all */
  linux_fs efs = make_fs(&empty);
  CHECK_EQ(linux_list_connectors(&efs, "/sys", c, 2), 0);
}

TEST(ignores_non_display_adapters) {
  CHECK(linux_bus_name_ignored("SMBus I801 adapter at efa0"));
  CHECK(linux_bus_name_ignored("Synopsys DesignWare I2C adapter"));
  CHECK(linux_bus_name_ignored("smbus PIIX4 adapter port 0 at 0b00"));
  CHECK(linux_bus_name_ignored("i2c-designware-pci"));
  CHECK(linux_bus_name_ignored("AMDGPU SMU 0"));
  CHECK(linux_bus_name_ignored("nvkm-0000:01:00.0-bus-0005"));
  CHECK(linux_bus_name_ignored("Intel GPIO bit-banging"));
  CHECK(linux_bus_name_ignored("CCGx UCSI"));
  CHECK(linux_bus_name_ignored("ELAN touchpad"));
  CHECK(linux_bus_name_ignored("HID over I2C"));
  CHECK(!linux_bus_name_ignored("NVIDIA i2c adapter 1 at 1:00.0"));
  CHECK(!linux_bus_name_ignored("i915 gmbus dpb"));
  CHECK(!linux_bus_name_ignored("AMDGPU DM i2c hw bus 0"));
  CHECK(linux_bus_name_ignored("")); /* an empty name cannot be vetted */
  CHECK(!linux_bus_name_ignored("SMB"));
}

TEST(candidate_buses_ascending_without_ignored) {
  fake_fs f = {{I2C_DEVICES}, 1};
  linux_fs fs = make_fs(&f);
  int buses[LINUX_MAX_BUSES];
  int n = linux_candidate_buses(&fs, "/sys", buses, LINUX_MAX_BUSES);
  CHECK_EQ(n, 2);
  if (n != 2) return;
  CHECK_EQ(buses[0], 4);
  CHECK_EQ(buses[1], 12);
  CHECK_EQ(linux_candidate_buses(&fs, "/sys", buses, 1), 1);
  CHECK_EQ(buses[0], 4);

  fake_fs none = {{DRM_BASE}, 1};
  linux_fs nfs = make_fs(&none);
  CHECK_EQ(linux_candidate_buses(&nfs, "/sys", buses, LINUX_MAX_BUSES), 0);

  /* A name file that is empty or only whitespace cannot be vetted either. */
  static const fs_entry blank[] = {
      {"/sys/bus/i2c/devices/i2c-6/name", TEXT("\n"), NULL},
      {"/sys/bus/i2c/devices/i2c-7/name", TEXT(""), NULL},
      {NULL, NULL, 0, NULL},
  };
  fake_fs b = {{blank}, 1};
  linux_fs bfs = make_fs(&b);
  CHECK_EQ(linux_candidate_buses(&bfs, "/sys", buses, LINUX_MAX_BUSES), 0);
}

/* ---- B1.2: fake /dev/i2c ------------------------------------------------------------------ */

#define FAKE_BUSES 16
#define FAKE_HANDLES 32
#define HANDLE_BASE 100
#define BUSY_ANY 0xFF

typedef struct {
  int configured[FAKE_BUSES];               /* unconfigured buses have no /dev node */
  linux_open_result open_result[FAKE_BUSES];
  const uint8_t *edid[FAKE_BUSES];          /* 128 bytes served at 0x50; NULL = no answer */
  mock_monitor *monitor[FAKE_BUSES];        /* device at 0x37; NULL = no answer */
  uint8_t busy_addr[FAKE_BUSES];            /* address claimed by a kernel driver, BUSY_ANY */

  int handle_open[FAKE_HANDLES];
  int handle_bus[FAKE_HANDLES];
  uint8_t handle_addr[FAKE_HANDLES];

  int opens, closes, bad_handles;
  int opened_bus[FAKE_BUSES];
  int edid_verified[FAKE_BUSES];  /* a full valid EDID was read from 0x50 on this bus */
  int writes_to_0x37[FAKE_BUSES];
  int traffic_to_0x37[FAKE_BUSES]; /* set_address(0x37), writes and reads at 0x37 */
  int unsafe_0x37;                 /* 0x37 traffic before a valid EDID came from 0x50 */
  int bad_0x50_writes;             /* any write to 0x50 other than the single 0x00 byte */
  int missing_0x51;                /* writes to 0x37 that do not start with 0x51 */
  int other_addresses;             /* set_address to anything but 0x50 and 0x37 */
  unsigned long slept_us;
} fake_io;

static int slot_of(fake_io *f, int handle) {
  int s = handle - HANDLE_BASE;
  if (s < 0 || s >= FAKE_HANDLES || !f->handle_open[s]) {
    f->bad_handles++;
    return -1;
  }
  return s;
}

static linux_open_result fake_open(void *ctx, int bus, int *handle) {
  fake_io *f = ctx;
  if (bus < 0 || bus >= FAKE_BUSES || !f->configured[bus]) return LINUX_OPEN_MISSING;
  if (f->open_result[bus] != LINUX_OPEN_OK) return f->open_result[bus];
  for (int s = 0; s < FAKE_HANDLES; s++) {
    if (f->handle_open[s]) continue;
    f->handle_open[s] = 1;
    f->handle_bus[s] = bus;
    f->handle_addr[s] = 0;
    f->opens++;
    f->opened_bus[bus]++;
    *handle = s + HANDLE_BASE;
    return LINUX_OPEN_OK;
  }
  return LINUX_OPEN_ERROR;
}

static void note_0x37(fake_io *f, int bus) {
  f->traffic_to_0x37[bus]++;
  if (!f->edid_verified[bus]) f->unsafe_0x37++;
}

static int fake_set_address(void *ctx, int handle, uint8_t addr, int *busy) {
  fake_io *f = ctx;
  *busy = 0;
  int s = slot_of(f, handle);
  if (s < 0) return -1;
  int bus = f->handle_bus[s];
  if (addr == 0x37) note_0x37(f, bus);
  else if (addr != 0x50) f->other_addresses++;
  if (f->busy_addr[bus] == BUSY_ANY || f->busy_addr[bus] == addr) {
    *busy = 1;
    return -1;
  }
  f->handle_addr[s] = addr;
  return 0;
}

static int fake_write(void *ctx, int handle, const uint8_t *buf, size_t n) {
  fake_io *f = ctx;
  int s = slot_of(f, handle);
  if (s < 0) return -1;
  int bus = f->handle_bus[s];
  if (f->handle_addr[s] == 0x50) {
    if (n != 1 || buf[0] != 0x00) f->bad_0x50_writes++;
    return f->edid[bus] ? 0 : -1;
  }
  if (f->handle_addr[s] == 0x37) {
    f->writes_to_0x37[bus]++;
    note_0x37(f, bus);
    if (n < 1 || buf[0] != 0x51) {
      f->missing_0x51++;
      return -1;
    }
    if (!f->monitor[bus]) return -1;
    ddc_transport t = mock_monitor_transport(f->monitor[bus]);
    return t.write(t.ctx, buf + 1, n - 1);
  }
  return -1; /* no address selected */
}

static int fake_read(void *ctx, int handle, uint8_t *buf, size_t n) {
  fake_io *f = ctx;
  int s = slot_of(f, handle);
  if (s < 0) return -1;
  int bus = f->handle_bus[s];
  if (f->handle_addr[s] == 0x50) {
    if (!f->edid[bus] || n > 128) return -1;
    memcpy(buf, f->edid[bus], n);
    edid_info e;
    if (n == 128 && edid_parse(f->edid[bus], 128, &e) == 0) f->edid_verified[bus] = 1;
    return 0;
  }
  if (f->handle_addr[s] == 0x37) {
    note_0x37(f, bus);
    if (!f->monitor[bus]) return -1;
    ddc_transport t = mock_monitor_transport(f->monitor[bus]);
    return t.read(t.ctx, buf, n);
  }
  return -1;
}

static void fake_close(void *ctx, int handle) {
  fake_io *f = ctx;
  int s = slot_of(f, handle);
  if (s < 0) return;
  f->handle_open[s] = 0;
  f->closes++;
}

static void fake_sleep(void *ctx, unsigned us) { ((fake_io *)ctx)->slept_us += us; }

static linux_io make_io(fake_io *f) {
  linux_io io = {fake_open, fake_set_address, fake_write, fake_read, fake_close, fake_sleep, f};
  return io;
}

static void fake_bus(fake_io *f, int bus, linux_open_result r, const uint8_t *edid, mock_monitor *m) {
  f->configured[bus] = 1;
  f->open_result[bus] = r;
  f->edid[bus] = edid;
  f->monitor[bus] = m;
}

static int open_handles(const fake_io *f) {
  int n = 0;
  for (int s = 0; s < FAKE_HANDLES; s++) n += f->handle_open[s];
  return n;
}

/* The safety rules, checked after every case. */
static void check_safe(const fake_io *f) {
  CHECK_EQ(f->unsafe_0x37, 0);
  CHECK_EQ(f->bad_0x50_writes, 0);
  CHECK_EQ(f->missing_0x51, 0);
  CHECK_EQ(f->other_addresses, 0);
  CHECK_EQ(f->bad_handles, 0);
}

static void release_all(ddc_display *d, int n) {
  for (int i = 0; i < n; i++) ddc_display_release(&d[i]);
}

/* ---- B1.2 fixtures ------------------------------------------------------------------------ */

static uint8_t EDID_OTHER[128];   /* valid, different serial */
static uint8_t EDID_SERIAL0[128]; /* valid, serial 0 */
static uint8_t EDID_NONAME[128];  /* valid, no 0xFC name descriptor */
static uint8_t EDID_BADSUM[128];  /* header OK, checksum wrong */
static const uint8_t NOT_EDID[128] = {0x92, 0x10, 0x0b, 0x02}; /* e.g. a DDR SPD EEPROM */

static void fix_checksum(uint8_t *b) {
  unsigned sum = 0;
  for (int i = 0; i < 127; i++) sum += b[i];
  b[127] = (uint8_t)((256 - sum % 256) % 256);
}

static void init_edids(void) {
  memcpy(EDID_OTHER, EDID_U3425WE, 128);
  EDID_OTHER[12] = 2;
  fix_checksum(EDID_OTHER);
  memcpy(EDID_SERIAL0, EDID_U3425WE, 128);
  EDID_SERIAL0[12] = 0;
  fix_checksum(EDID_SERIAL0);
  memcpy(EDID_NONAME, EDID_U3425WE, 128);
  EDID_NONAME[54 + 2 * 18 + 3] = 0x10; /* the 0xFC descriptor becomes a dummy one */
  fix_checksum(EDID_NONAME);
  memcpy(EDID_BADSUM, EDID_U3425WE, 128);
  EDID_BADSUM[127] ^= 0x01;
}

static const fs_entry I2C_NV4[] = {
    {"/sys/bus/i2c/devices/i2c-4/name", TEXT("NVIDIA i2c adapter 1 at 1:00.0\n"), NULL},
    {NULL, NULL, 0, NULL},
};

static const fs_entry I2C_NV45[] = {
    {"/sys/bus/i2c/devices/i2c-4/name", TEXT("NVIDIA i2c adapter 1 at 1:00.0\n"), NULL},
    {"/sys/bus/i2c/devices/i2c-5/name", TEXT("NVIDIA i2c adapter 2 at 1:00.0\n"), NULL},
    {NULL, NULL, 0, NULL},
};

/* A second connector with the same EDID as card1-DP-3 and no bus. */
static const fs_entry CONN_DP6_NOBUS[] = {
    {"/sys/class/drm/card1-DP-6/status", TEXT("connected\n"), NULL},
    {"/sys/class/drm/card1-DP-6/edid", EDID_U3425WE, 128, NULL},
    {NULL, NULL, 0, NULL},
};

static const fs_entry CONN_DP1_S0[] = {
    {"/sys/class/drm/card0-DP-1/status", TEXT("connected\n"), NULL},
    {"/sys/class/drm/card0-DP-1/edid", EDID_SERIAL0, 128, NULL},
    {"/sys/class/drm/card0-DP-1/i2c-7/name", TEXT("DPDDC-B\n"), NULL},
    {NULL, NULL, 0, NULL},
};

static const fs_entry CONN_HDMI1_S0[] = {
    {"/sys/class/drm/card0-HDMI-A-1/status", TEXT("connected\n"), NULL},
    {"/sys/class/drm/card0-HDMI-A-1/edid", EDID_SERIAL0, 128, NULL},
    {"/sys/class/drm/card0-HDMI-A-1/ddc", NULL, 0, "../../i2c-3"},
    {NULL, NULL, 0, NULL},
};

/* Connected, no EDID in sysfs. VGA-1 has a bus; VGA-2 has none. */
static const fs_entry CONN_VGA_NOEDID[] = {
    {"/sys/class/drm/card0-VGA-1/status", TEXT("connected\n"), NULL},
    {"/sys/class/drm/card0-VGA-1/ddc", NULL, 0, "../../i2c-5"},
    {"/sys/class/drm/card0-VGA-2/status", TEXT("connected\n"), NULL},
    {NULL, NULL, 0, NULL},
};

/* ---- B1.2: transport and enumeration ------------------------------------------------------ */

typedef struct {
  fake_fs fs_tables;
  linux_fs fs;
  fake_io io;
  linux_io lio;
  ddc_display d[DDC_MAX_DISPLAYS];
  int n;
} rig;

static void rig_init(rig *r, const fake_fs *tables) {
  memset(r, 0, sizeof *r);
  r->fs_tables = *tables;
  r->fs = make_fs(&r->fs_tables);
  r->lio = make_io(&r->io);
}

static int rig_run(rig *r, int max) {
  r->n = linux_enumerate_with(&r->fs, &r->lio, "/sys", r->d, max);
  return r->n;
}

TEST(read_edid_checks_header_and_checksum) {
  static rig r;
  fake_fs t = {{DRM_BASE}, 1};
  rig_init(&r, &t);
  fake_bus(&r.io, 1, LINUX_OPEN_OK, EDID_U3425WE, NULL);
  fake_bus(&r.io, 2, LINUX_OPEN_OK, EDID_BADSUM, NULL);
  fake_bus(&r.io, 3, LINUX_OPEN_OK, NOT_EDID, NULL);
  fake_bus(&r.io, 4, LINUX_OPEN_OK, NULL, NULL);
  fake_bus(&r.io, 5, LINUX_OPEN_OK, EDID_U3425WE, NULL);
  r.io.busy_addr[5] = 0x50;

  uint8_t out[128];
  int h;
  CHECK_EQ(r.lio.open_bus(&r.io, 1, &h), LINUX_OPEN_OK);
  CHECK_EQ(linux_read_edid(&r.lio, h, out), 0);
  CHECK(memcmp(out, EDID_U3425WE, 128) == 0);
  CHECK_EQ(r.io.handle_addr[h - HANDLE_BASE], 0x50); /* left at 0x50 */
  for (int bus = 2; bus <= 5; bus++) {
    CHECK_EQ(r.lio.open_bus(&r.io, bus, &h), LINUX_OPEN_OK);
    CHECK(linux_read_edid(&r.lio, h, out) != 0);
  }
  check_safe(&r.io);
}

TEST(a_dp1_on_bus7_speaks_ddc) {
  static rig r;
  static mock_monitor m;
  fake_fs t = {{DRM_BASE, CONN_DP1}, 2};
  rig_init(&r, &t);
  mock_monitor_init_u3425we(&m);
  fake_bus(&r.io, 7, LINUX_OPEN_OK, EDID_U3425WE, &m);

  CHECK_EQ(rig_run(&r, DDC_MAX_DISPLAYS), 1);
  if (r.n != 1) return;
  ddc_display *d = &r.d[0];
  CHECK_STR(d->info.name, "DELL U3425WE");
  CHECK_STR(d->info.key, "DEL-41537-1");
  CHECK_STR(d->info.issue, "");
  CHECK_STR(d->info.vendor, "DEL");
  CHECK_EQ(d->info.product_id, 41537);
  CHECK_EQ(d->info.serial, 1);
  CHECK_STR(d->info.serial_text, "MOCK001");
  CHECK_EQ(d->info.year, 2024);
  CHECK(d->ops != NULL);
  if (!d->ops) return;
  /* the raw DDC/CI protocol with the default (real-monitor) timing, plus a release */
  CHECK(d->ops->get_vcp == DDC_RAW_DISPLAY_OPS.get_vcp);
  CHECK(d->ops->set_vcp == DDC_RAW_DISPLAY_OPS.set_vcp);
  CHECK(d->ops->read_caps == DDC_RAW_DISPLAY_OPS.read_caps);
  CHECK(d->ops->release != NULL);
  CHECK(memcmp(&d->timing, &DDC_DEFAULT_TIMING, sizeof d->timing) == 0);

  ddc_vcp_value v;
  CHECK_EQ(d->ops->get_vcp(d, 0x10, &v), DDC_OK);
  CHECK_EQ(v.current, 60);
  CHECK_EQ(d->ops->set_vcp(d, 0x10, 20), DDC_OK);
  CHECK_EQ(d->ops->get_vcp(d, 0x10, &v), DDC_OK);
  CHECK_EQ(v.current, 20);
  char caps[2048];
  size_t len = 0;
  CHECK_EQ(d->ops->read_caps(d, caps, sizeof caps, &len), DDC_OK);
  CHECK(strncmp(caps, "(prot(monitor)", 14) == 0);
  CHECK(r.io.writes_to_0x37[7] > 0);
  CHECK(r.io.slept_us > 0); /* real timing goes through io->sleep_us */
  CHECK_EQ(open_handles(&r.io), 1);
  check_safe(&r.io);

  /* (h) releasing the display closes its handle */
  ddc_display_release(d);
  CHECK_EQ(r.io.closes, r.io.opens);
  CHECK_EQ(open_handles(&r.io), 0);
  CHECK(d->ops == NULL && d->impl == NULL);
  check_safe(&r.io);
}

static void expect_issue(linux_open_result open, uint8_t busy_addr, const char *issue) {
  static rig r;
  static mock_monitor m;
  fake_fs t = {{DRM_BASE, CONN_DP1}, 2};
  rig_init(&r, &t);
  mock_monitor_init_u3425we(&m);
  fake_bus(&r.io, 7, open, EDID_U3425WE, &m);
  r.io.busy_addr[7] = busy_addr;

  CHECK_EQ(rig_run(&r, DDC_MAX_DISPLAYS), 1);
  if (r.n != 1) return;
  CHECK_STR(r.d[0].info.issue, issue);
  CHECK(r.d[0].ops == NULL && r.d[0].impl == NULL);
  CHECK_STR(r.d[0].info.name, "DELL U3425WE"); /* identity still comes from sysfs */
  CHECK_STR(r.d[0].info.key, "DEL-41537-1");
  CHECK_EQ(r.io.writes_to_0x37[7], 0);
  CHECK_EQ(m.writes + m.reads, 0);
  CHECK_EQ(open_handles(&r.io), 0);
  check_safe(&r.io);
  release_all(r.d, r.n);
  CHECK_EQ(r.io.closes, r.io.opens);
}

TEST(b_dev_node_missing) { expect_issue(LINUX_OPEN_MISSING, 0, "I2C_DEV_MISSING"); }
TEST(c_permission_denied) { expect_issue(LINUX_OPEN_DENIED, 0, "I2C_PERMISSION"); }
TEST(d_address_busy) {
  expect_issue(LINUX_OPEN_OK, BUSY_ANY, "I2C_BUSY");
  expect_issue(LINUX_OPEN_OK, 0x37, "I2C_BUSY");
  expect_issue(LINUX_OPEN_OK, 0x50, "I2C_BUSY");
}
TEST(open_error_is_no_bus) { expect_issue(LINUX_OPEN_ERROR, 0, "NO_I2C_BUS"); }

TEST(sysfs_bus_without_matching_valid_edid_gets_no_ddc) {
  const uint8_t *bad[] = {NOT_EDID, EDID_BADSUM, NULL, EDID_OTHER};
  for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
    static rig r;
    static mock_monitor m;
    fake_fs t = {{DRM_BASE, CONN_DP1}, 2};
    rig_init(&r, &t);
    mock_monitor_init_u3425we(&m); /* something answers at 0x37, but must not be asked */
    fake_bus(&r.io, 7, LINUX_OPEN_OK, bad[i], &m);
    CHECK_EQ(rig_run(&r, DDC_MAX_DISPLAYS), 1);
    if (r.n != 1) continue;
    CHECK_STR(r.d[0].info.issue, "NO_I2C_BUS");
    CHECK(r.d[0].ops == NULL);
    CHECK_EQ(r.io.traffic_to_0x37[7], 0);
    CHECK_EQ(m.writes + m.reads, 0);
    CHECK_EQ(open_handles(&r.io), 0);
    check_safe(&r.io);
  }
}

TEST(e_nvidia_bus_matched_by_edid) {
  static rig r;
  static mock_monitor m;
  fake_fs t = {{DRM_BASE, CONN_DP3_NOBUS, I2C_NV4}, 3};
  rig_init(&r, &t);
  mock_monitor_init_u3425we(&m);
  fake_bus(&r.io, 4, LINUX_OPEN_OK, EDID_U3425WE, &m);

  CHECK_EQ(rig_run(&r, DDC_MAX_DISPLAYS), 1);
  if (r.n != 1) return;
  CHECK_STR(r.d[0].info.issue, "");
  CHECK_STR(r.d[0].info.name, "DELL U3425WE");
  CHECK(r.d[0].ops != NULL);
  if (!r.d[0].ops) return;
  ddc_vcp_value v;
  CHECK_EQ(r.d[0].ops->get_vcp(&r.d[0], 0x10, &v), DDC_OK);
  CHECK_EQ(v.current, 60);
  CHECK(r.io.writes_to_0x37[4] > 0);
  CHECK_EQ(open_handles(&r.io), 1);
  check_safe(&r.io);
  release_all(r.d, r.n);
  CHECK_EQ(open_handles(&r.io), 0);
}

TEST(f_different_edid_is_never_used) {
  static rig r;
  static mock_monitor m;
  fake_fs t = {{DRM_BASE, CONN_DP3_NOBUS, I2C_NV4}, 3};
  rig_init(&r, &t);
  mock_monitor_init_u3425we(&m);
  fake_bus(&r.io, 4, LINUX_OPEN_OK, EDID_OTHER, &m);

  CHECK_EQ(rig_run(&r, DDC_MAX_DISPLAYS), 1);
  if (r.n != 1) return;
  CHECK_STR(r.d[0].info.issue, "NO_I2C_BUS");
  CHECK(r.d[0].ops == NULL);
  CHECK_EQ(r.io.writes_to_0x37[4], 0);
  CHECK_EQ(r.io.traffic_to_0x37[4], 0);
  CHECK_EQ(open_handles(&r.io), 0);
  check_safe(&r.io);
}

/* When the candidate buses cannot be opened, say why rather than NO_I2C_BUS. */
TEST(unopenable_candidates_report_the_reason) {
  static const struct { linux_open_result open; const char *issue; } cases[] = {
      {LINUX_OPEN_MISSING, "I2C_DEV_MISSING"},
      {LINUX_OPEN_DENIED, "I2C_PERMISSION"},
      {LINUX_OPEN_ERROR, "NO_I2C_BUS"},
  };
  for (int i = 0; i < 3; i++) {
    static rig r;
    fake_fs t = {{DRM_BASE, CONN_DP3_NOBUS, I2C_NV4}, 3};
    rig_init(&r, &t);
    fake_bus(&r.io, 4, cases[i].open, EDID_U3425WE, NULL);
    CHECK_EQ(rig_run(&r, DDC_MAX_DISPLAYS), 1);
    if (r.n != 1) continue;
    CHECK_STR(r.d[0].info.issue, cases[i].issue);
    CHECK_EQ(open_handles(&r.io), 0);
    check_safe(&r.io);
  }
}

TEST(g_no_drm_connectors_scans_candidates) {
  const fake_fs layouts[] = {
      {{DRM_BASE, I2C_NV45}, 2}, /* card0 but no connectors */
      {{I2C_NV45}, 1},           /* no /sys/class/drm at all */
  };
  for (int i = 0; i < 2; i++) {
    static rig r;
    static mock_monitor m4, m5;
    rig_init(&r, &layouts[i]);
    mock_monitor_init_u3425we(&m4);
    mock_monitor_init_u3425we(&m5);
    fake_bus(&r.io, 4, LINUX_OPEN_OK, EDID_U3425WE, &m4);
    fake_bus(&r.io, 5, LINUX_OPEN_OK, NOT_EDID, &m5);

    CHECK_EQ(rig_run(&r, DDC_MAX_DISPLAYS), 1);
    if (r.n != 1) continue;
    CHECK_STR(r.d[0].info.name, "DELL U3425WE");
    CHECK_STR(r.d[0].info.key, "DEL-41537-1");
    CHECK_STR(r.d[0].info.issue, "");
    ddc_vcp_value v;
    CHECK(r.d[0].ops && r.d[0].ops->get_vcp(&r.d[0], 0x10, &v) == DDC_OK);
    CHECK_EQ(r.io.writes_to_0x37[5], 0);
    CHECK_EQ(r.io.traffic_to_0x37[5], 0);
    CHECK_EQ(m5.writes + m5.reads, 0);
    check_safe(&r.io);
    release_all(r.d, r.n);
    CHECK_EQ(open_handles(&r.io), 0);
  }
}

/* /sys/class/drm lists more entries than one read holds, and the laptop panel is past the
 * cut. A listing that may be cut off must not look like "no DRM", or the blind fallback scan
 * would treat the panel's bus as an external monitor. */
TEST(full_drm_listing_never_falls_back_to_a_blind_scan) {
  static char paths[128][48];
  static fs_entry filler[129];
  for (int i = 0; i < 128; i++) {
    snprintf(paths[i], sizeof paths[i], "/sys/class/drm/renderD%d/dev", 128 + i);
    filler[i] = (fs_entry){paths[i], TEXT("226:128\n"), NULL};
  }
  filler[128] = (fs_entry){NULL, NULL, 0, NULL};
  static const fs_entry panel_bus[] = {
      {"/sys/bus/i2c/devices/i2c-1/name", TEXT("DPDDC-A\n"), NULL},
      {NULL, NULL, 0, NULL},
  };
  static rig r;
  static mock_monitor m;
  fake_fs t = {{filler, CONN_EDP1, panel_bus}, 3};
  rig_init(&r, &t);
  mock_monitor_init_u3425we(&m);
  fake_bus(&r.io, 1, LINUX_OPEN_OK, EDID_U3425WE, &m);
  CHECK_EQ(rig_run(&r, DDC_MAX_DISPLAYS), 0);
  CHECK_EQ(r.io.opens, 0);
  check_safe(&r.io);
  release_all(r.d, r.n);
}

/* Only a laptop panel and an empty port: no fallback scan, so no bus is touched. */
TEST(internal_panel_only_touches_nothing) {
  static rig r;
  static mock_monitor m;
  fake_fs t = {{DRM_BASE, CONN_EDP1, CONN_DP2_OFF, I2C_NV45}, 4};
  rig_init(&r, &t);
  mock_monitor_init_u3425we(&m);
  fake_bus(&r.io, 1, LINUX_OPEN_OK, EDID_U3425WE, &m);
  fake_bus(&r.io, 4, LINUX_OPEN_OK, EDID_U3425WE, &m);
  fake_bus(&r.io, 8, LINUX_OPEN_OK, EDID_U3425WE, &m);
  CHECK_EQ(rig_run(&r, DDC_MAX_DISPLAYS), 0);
  CHECK_EQ(r.io.opens, 0);
  check_safe(&r.io);
}

TEST(each_bus_is_matched_once) {
  static rig r;
  static mock_monitor m;
  fake_fs t = {{DRM_BASE, CONN_DP3_NOBUS, CONN_DP6_NOBUS, I2C_NV4}, 4};
  rig_init(&r, &t);
  mock_monitor_init_u3425we(&m);
  fake_bus(&r.io, 4, LINUX_OPEN_OK, EDID_U3425WE, &m);
  CHECK_EQ(rig_run(&r, DDC_MAX_DISPLAYS), 2);
  if (r.n != 2) return;
  CHECK_STR(r.d[0].info.issue, "");
  CHECK_STR(r.d[1].info.issue, "NO_I2C_BUS");
  CHECK_EQ(open_handles(&r.io), 1);
  check_safe(&r.io);
  release_all(r.d, r.n);
  CHECK_EQ(open_handles(&r.io), 0);
}

TEST(sysfs_buses_are_not_candidates_for_others) {
  /* DP-1 owns bus 7 through sysfs; DP-3 (no bus) must not take it even with the same EDID. */
  static const fs_entry nv7[] = {
      {"/sys/bus/i2c/devices/i2c-7/name", TEXT("DPDDC-B\n"), NULL},
      {NULL, NULL, 0, NULL},
  };
  static rig r;
  static mock_monitor m;
  fake_fs t = {{DRM_BASE, CONN_DP1, CONN_DP3_NOBUS, nv7}, 4};
  rig_init(&r, &t);
  mock_monitor_init_u3425we(&m);
  fake_bus(&r.io, 7, LINUX_OPEN_OK, EDID_U3425WE, &m);
  CHECK_EQ(rig_run(&r, DDC_MAX_DISPLAYS), 2);
  if (r.n != 2) return;
  CHECK_STR(r.d[0].info.name, "DELL U3425WE");
  CHECK_STR(r.d[0].info.issue, "");
  CHECK_STR(r.d[1].info.issue, "NO_I2C_BUS");
  CHECK_EQ(r.io.opened_bus[7], 1);
  check_safe(&r.io);
  release_all(r.d, r.n);
}

TEST(serial_zero_keys_use_the_position) {
  static rig r;
  static mock_monitor m3, m7;
  fake_fs t = {{DRM_BASE, CONN_HDMI1_S0, CONN_DP1_S0}, 3};
  rig_init(&r, &t);
  mock_monitor_init_u3425we(&m3);
  mock_monitor_init_u3425we(&m7);
  fake_bus(&r.io, 3, LINUX_OPEN_OK, EDID_SERIAL0, &m3);
  fake_bus(&r.io, 7, LINUX_OPEN_OK, EDID_SERIAL0, &m7);
  CHECK_EQ(rig_run(&r, DDC_MAX_DISPLAYS), 2);
  if (r.n != 2) return;
  CHECK_STR(r.d[0].info.key, "DEL-41537-port0"); /* DP-1 sorts first */
  CHECK_STR(r.d[1].info.key, "DEL-41537-port1");
  check_safe(&r.io);
  release_all(r.d, r.n);
  CHECK_EQ(open_handles(&r.io), 0);
}

TEST(identity_from_the_bus_and_name_fallback) {
  static rig r;
  static mock_monitor m;
  fake_fs t = {{DRM_BASE, CONN_VGA_NOEDID}, 2};
  rig_init(&r, &t);
  mock_monitor_init_u3425we(&m);
  fake_bus(&r.io, 5, LINUX_OPEN_OK, EDID_NONAME, &m);
  CHECK_EQ(rig_run(&r, DDC_MAX_DISPLAYS), 2);
  if (r.n != 2) return;
  /* VGA-1: no EDID in sysfs, so the EDID read from the bus names it */
  CHECK_STR(r.d[0].info.name, "External display 1");
  CHECK_STR(r.d[0].info.vendor, "DEL");
  CHECK_STR(r.d[0].info.key, "DEL-41537-1");
  CHECK_STR(r.d[0].info.issue, "");
  /* VGA-2: nothing known at all */
  CHECK_STR(r.d[1].info.name, "External display 2");
  CHECK_STR(r.d[1].info.key, "UNK-0-port1");
  CHECK_STR(r.d[1].info.issue, "NO_I2C_BUS");
  check_safe(&r.io);
  release_all(r.d, r.n);
  CHECK_EQ(open_handles(&r.io), 0);
}

TEST(stops_at_max) {
  static rig r;
  static mock_monitor m3, m7;
  fake_fs t = {{DRM_BASE, CONN_HDMI1, CONN_DP1}, 3};
  rig_init(&r, &t);
  mock_monitor_init_u3425we(&m3);
  mock_monitor_init_u3425we(&m7);
  fake_bus(&r.io, 3, LINUX_OPEN_OK, EDID_U3425WE, &m3);
  fake_bus(&r.io, 7, LINUX_OPEN_OK, EDID_U3425WE, &m7);
  CHECK_EQ(rig_run(&r, 1), 1);
  CHECK_EQ(r.io.opened_bus[3], 0);
  release_all(r.d, r.n);
  CHECK_EQ(rig_run(&r, 0), 0);
  CHECK_EQ(linux_enumerate_with(&r.fs, &r.lio, "/sys", NULL, 4), 0);
  CHECK_EQ(open_handles(&r.io), 0);
  check_safe(&r.io);
}

TEST(transport_prefixes_0x51) {
  static rig r;
  static mock_monitor m;
  fake_fs t = {{DRM_BASE, CONN_DP1}, 2};
  rig_init(&r, &t);
  mock_monitor_init_u3425we(&m);
  fake_bus(&r.io, 7, LINUX_OPEN_OK, EDID_U3425WE, &m);
  CHECK_EQ(rig_run(&r, DDC_MAX_DISPLAYS), 1);
  if (r.n != 1 || !r.d[0].ops) return;
  uint8_t pkt[DDC_MAX_PACKET];
  size_t n = ddc_build_get_vcp(0x10, pkt, sizeof pkt);
  CHECK_EQ(r.d[0].transport.write(r.d[0].transport.ctx, pkt, n), 0);
  CHECK_EQ(m.writes, 1); /* the mock got the packet without the 0x51 */
  uint8_t big[DDC_MAX_PACKET + 1] = {0};
  CHECK(r.d[0].transport.write(r.d[0].transport.ctx, big, sizeof big) != 0);
  check_safe(&r.io);
  release_all(r.d, r.n);
}

int main(void) {
  init_edids();
  RUN(lists_connected_external_connectors_sorted);
  RUN(finds_bus_under_drm_dp_aux);
  RUN(skips_built_in_panels);
  RUN(connector_without_edid_and_odd_names);
  RUN(respects_max_and_missing_drm);
  RUN(ignores_non_display_adapters);
  RUN(candidate_buses_ascending_without_ignored);

  RUN(read_edid_checks_header_and_checksum);
  RUN(a_dp1_on_bus7_speaks_ddc);
  RUN(b_dev_node_missing);
  RUN(c_permission_denied);
  RUN(d_address_busy);
  RUN(open_error_is_no_bus);
  RUN(sysfs_bus_without_matching_valid_edid_gets_no_ddc);
  RUN(e_nvidia_bus_matched_by_edid);
  RUN(f_different_edid_is_never_used);
  RUN(unopenable_candidates_report_the_reason);
  RUN(g_no_drm_connectors_scans_candidates);
  RUN(full_drm_listing_never_falls_back_to_a_blind_scan);
  RUN(internal_panel_only_touches_nothing);
  RUN(each_bus_is_matched_once);
  RUN(sysfs_buses_are_not_candidates_for_others);
  RUN(serial_zero_keys_use_the_position);
  RUN(identity_from_the_bus_and_name_fallback);
  RUN(stops_at_max);
  RUN(transport_prefixes_0x51);
  return CHECK_SUMMARY();
}
