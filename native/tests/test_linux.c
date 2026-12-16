/* Linux backend logic against a fake sysfs. Runs on every OS: no Linux headers. */
#include <stdlib.h>
#include <string.h>

#include "check.h"
#include "fixtures/edid_u3425we_sanitized.h"
#include "linux_discovery.h"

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
  CHECK(!linux_bus_name_ignored(""));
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
}

int main(void) {
  RUN(lists_connected_external_connectors_sorted);
  RUN(finds_bus_under_drm_dp_aux);
  RUN(skips_built_in_panels);
  RUN(connector_without_edid_and_odd_names);
  RUN(respects_max_and_missing_drm);
  RUN(ignores_non_display_adapters);
  RUN(candidate_buses_ascending_without_ignored);
  return CHECK_SUMMARY();
}
