#include "platform_windows_internal.h"

#include <setupapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "edid.h"
#include "win_logic.h"

/* MinGW's ntddvdeo.h omits GUID_DEVINTERFACE_MONITOR. */
static const GUID monitor_class = {
    0xe6f07b5f, 0xee97, 0x4a90, {0xb0, 0x76, 0x33, 0xf5, 0x7b, 0xf4, 0xea, 0xa7}};

static void read_edid(const WCHAR *path, win_identity *id) {
  char wanted[512];
  if (!*path || !WideCharToMultiByte(CP_UTF8, 0, path, -1, wanted, sizeof wanted, NULL, NULL)) return;
  HDEVINFO devices = SetupDiGetClassDevsW(&monitor_class, NULL, NULL,
                                         DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
  if (devices == INVALID_HANDLE_VALUE) return;
  SP_DEVICE_INTERFACE_DATA iface = {.cbSize = sizeof iface};
  for (DWORD i = 0; SetupDiEnumDeviceInterfaces(devices, NULL, &monitor_class, i, &iface); i++) {
    DWORD bytes = 0;
    SetupDiGetDeviceInterfaceDetailW(devices, &iface, NULL, 0, &bytes, NULL);
    if (bytes < sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W)) continue;
    SP_DEVICE_INTERFACE_DETAIL_DATA_W *detail = malloc(bytes);
    if (!detail) break;
    detail->cbSize = sizeof *detail;
    SP_DEVINFO_DATA dev = {.cbSize = sizeof dev};
    char actual[sizeof wanted];
    int match = SetupDiGetDeviceInterfaceDetailW(devices, &iface, detail, bytes, NULL, &dev) &&
                WideCharToMultiByte(CP_UTF8, 0, detail->DevicePath, -1, actual, sizeof actual, NULL, NULL) &&
                winl_path_equal(wanted, actual);
    free(detail);
    if (!match) continue;

    HKEY key = SetupDiOpenDevRegKey(devices, &dev, DICS_FLAG_GLOBAL, 0, DIREG_DEV, KEY_READ);
    if (key != INVALID_HANDLE_VALUE) {
      BYTE data[256 * 128]; /* base block and up to 255 extensions */
      DWORD type, size = sizeof data;
      if (RegQueryValueExW(key, L"EDID", NULL, &type, data, &size) == ERROR_SUCCESS &&
          type == REG_BINARY && size >= sizeof id->edid)
        memcpy(id->edid, data, sizeof id->edid);
      RegCloseKey(key);
    }
    break;
  }
  SetupDiDestroyDeviceInfoList(devices);
}

/* Match the nth physical monitor to the nth active target on its GDI source. */
static int monitor_identity(const WCHAR *device, int index, win_identity *id) {
  UINT32 np, nm;
  if (GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &np, &nm) != ERROR_SUCCESS) return 0;
  DISPLAYCONFIG_PATH_INFO *paths = calloc(np, sizeof *paths);
  DISPLAYCONFIG_MODE_INFO *modes = calloc(nm, sizeof *modes);
  int found = 0;
  if (paths && modes && QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &np, paths, &nm, modes, NULL)
                            == ERROR_SUCCESS) {
    for (UINT32 i = 0; i < np; i++) {
      DISPLAYCONFIG_PATH_INFO *p = &paths[i];
      DISPLAYCONFIG_SOURCE_DEVICE_NAME source = {
          .header = {DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME, sizeof source,
                     p->sourceInfo.adapterId, p->sourceInfo.id}};
      if (DisplayConfigGetDeviceInfo(&source.header) != ERROR_SUCCESS ||
          _wcsicmp(source.viewGdiDeviceName, device) || index-- != 0) continue;
      found = 1;
      id->technology = p->targetInfo.outputTechnology;
      DISPLAYCONFIG_TARGET_DEVICE_NAME target = {
          .header = {DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_NAME, sizeof target,
                     p->targetInfo.adapterId, p->targetInfo.id}};
      if (DisplayConfigGetDeviceInfo(&target.header) == ERROR_SUCCESS) {
        id->technology = target.outputTechnology;
        memcpy(id->friendly, target.monitorFriendlyDeviceName, sizeof id->friendly);
        if (!winl_is_internal_output(id->technology)) read_edid(target.monitorDevicePath, id);
      }
      break;
    }
  }
  free(modes);
  free(paths);
  return found;
}

static const win_api WIN_REAL_API = {
    EnumDisplayMonitors, GetMonitorInfoW, GetNumberOfPhysicalMonitorsFromHMONITOR,
    GetPhysicalMonitorsFromHMONITOR, DestroyPhysicalMonitor, GetVCPFeatureAndVCPFeatureReply,
    SetVCPFeature, GetCapabilitiesStringLength, CapabilitiesRequestAndCapabilitiesReply,
    GetLastError, Sleep, WideCharToMultiByte, monitor_identity};

typedef struct {
  const win_api *api;
  HANDLE handle;
} win_monitor;

static int retry(win_monitor *m, int attempt, ddc_status *status) {
  *status = winl_map_error(m->api->error());
  if (attempt >= 2 || !winl_should_retry(*status)) return 0;
  m->api->sleep(50);
  return 1;
}

static ddc_status get_vcp(ddc_display *d, uint8_t code, ddc_vcp_value *out) {
  win_monitor *m = d->impl;
  DWORD current, maximum;
  MC_VCP_CODE_TYPE type;
  ddc_status status;
  int attempt = 0;
  while (!m->api->get(m->handle, code, &type, &current, &maximum))
    if (!retry(m, attempt++, &status)) return status;
  *out = (ddc_vcp_value){code, winl_vcp_type(type), (uint16_t)maximum, (uint16_t)current};
  return DDC_OK;
}

static ddc_status set_vcp(ddc_display *d, uint8_t code, uint16_t value) {
  win_monitor *m = d->impl;
  ddc_status status;
  int attempt = 0;
  while (!m->api->set(m->handle, code, value))
    if (!retry(m, attempt++, &status)) return status;
  return DDC_OK;
}

static ddc_status read_caps(ddc_display *d, char *buf, size_t cap, size_t *out_len) {
  win_monitor *m = d->impl;
  DWORD length;
  ddc_status status;
  int attempt = 0;
  while (!m->api->length(m->handle, &length))
    if (!retry(m, attempt++, &status)) return status;
  if (!length || length > cap) return DDC_ERR_FORMAT;
  attempt = 0;
  while (!m->api->caps(m->handle, buf, length))
    if (!retry(m, attempt++, &status)) return status;
  *out_len = winl_clean_caps(buf, length, buf, cap);
  return DDC_OK;
}

static void release(ddc_display *d) {
  win_monitor *m = d->impl;
  m->api->destroy(m->handle);
  free(m);
}

static const ddc_display_ops ops = {get_vcp, set_vcp, read_caps, release};

typedef struct {
  const win_api *api;
  ddc_display *out;
  int used, limit;
} enumeration;

static void copy_name(const win_api *api, ddc_display_info *info, const WCHAR *name) {
  char utf8[4 * PHYSICAL_MONITOR_DESCRIPTION_SIZE];
  if (!api->convert(CP_UTF8, 0, name, -1, utf8, sizeof utf8, NULL, NULL)) return;
  size_t n = strlen(utf8);
  if (n >= sizeof info->name) {
    n = sizeof info->name - 1;
    while ((utf8[n] & 0xc0) == 0x80) n--;
  }
  memcpy(info->name, utf8, n);
  info->name[n] = 0;
}

static void add_display(enumeration *e, const WCHAR *device, int index, PHYSICAL_MONITOR *p) {
  if (e->used >= e->limit) return;
  win_identity id = {0};
  if (!e->api->monitor_identity(device, index, &id) || winl_is_internal_output(id.technology)) return;

  ddc_display *d = &e->out[e->used];
  *d = (ddc_display){0};
  ddc_display_info *info = &d->info;
  edid_info edid;
  if (!edid_parse(id.edid, sizeof id.edid, &edid)) {
    strcpy(info->vendor, edid.vendor);
    info->product_id = edid.product_id;
    info->serial = edid.serial;
    info->year = edid.year;
    strcpy(info->serial_text, edid.serial_text);
    strcpy(info->name, edid.name);
  } else {
    strcpy(info->vendor, "UNK");
  }
  if (!info->name[0]) copy_name(e->api, info, id.friendly);
  if (!info->name[0] && p) copy_name(e->api, info, p->szPhysicalMonitorDescription);
  if (!info->name[0]) snprintf(info->name, sizeof info->name, "External display %d", e->used + 1);
  ddc_display_make_key(info, e->used);

  if (p && p->hPhysicalMonitor) {
    win_monitor *m = malloc(sizeof *m);
    if (!m) return;
    *m = (win_monitor){e->api, p->hPhysicalMonitor};
    p->hPhysicalMonitor = NULL; /* ownership transfers to release() */
    d->impl = m;
    d->ops = &ops;
  } else {
    strcpy(info->issue, "NO_PHYSICAL_MONITOR");
  }
  e->used++;
}

static BOOL CALLBACK visit(HMONITOR monitor, HDC dc, LPRECT rect, LPARAM data) {
  (void)dc;
  (void)rect;
  enumeration *e = (enumeration *)data;
  MONITORINFOEXW info = {.cbSize = sizeof info};
  if (!e->api->info(monitor, (MONITORINFO *)&info)) return TRUE;
  DWORD n = 0;
  if (!e->api->count(monitor, &n)) n = 0;
  PHYSICAL_MONITOR *p = n ? calloc(n, sizeof *p) : NULL;
  if (p && e->api->physical(monitor, n, p)) {
    for (DWORD i = 0; i < n; i++) add_display(e, info.szDevice, i, &p[i]);
  } else {
    add_display(e, info.szDevice, 0, NULL);
  }
  /* Includes skipped panels, overflow and partially filled arrays on failure. */
  if (p) {
    for (DWORD i = 0; i < n; i++)
      if (p[i].hPhysicalMonitor) e->api->destroy(p[i].hPhysicalMonitor);
    free(p);
  }
  return e->used < e->limit;
}

int win_enumerate_with(const win_api *api, ddc_display *out, int max) {
  enumeration e = {api, out, 0, max};
  if (max > 0) api->enumerate(NULL, NULL, visit, (LPARAM)&e);
  return e.used;
}

const char *ddc_platform_name(void) { return "windows"; }

int ddc_platform_enumerate(ddc_display *out, int max) {
  return win_enumerate_with(&WIN_REAL_API, out, max);
}
