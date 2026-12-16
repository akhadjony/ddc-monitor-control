#define WIN32_NO_STATUS
#include "platform_windows_internal.h"
#undef WIN32_NO_STATUS
#include <ntstatus.h>
#include <string.h>

#include "check.h"
#include "fixtures/edid_u3425we_sanitized.h"
#include "win_logic.h"

TEST(sdk_values) {
  CHECK_EQ(WINL_ERROR_GEN_FAILURE, ERROR_GEN_FAILURE);
#ifdef ERROR_GRAPHICS_I2C_NOT_SUPPORTED
#define SDK(name) ERROR_GRAPHICS_##name
#else
  /* MinGW only ships the NTSTATUS counterparts. Graphics HRESULTs for
     this group use FACILITY_GRAPHICS and the same code plus 0x2000. */
#define SDK(name) (0xc0002000UL | (FACILITY_GRAPHICS << 16) | (STATUS_GRAPHICS_##name & 0xffff))
#endif
#define VERIFY(name) CHECK_EQ(WINL_ERROR_GRAPHICS_##name, SDK(name))
  VERIFY(I2C_NOT_SUPPORTED);
  VERIFY(I2C_DEVICE_DOES_NOT_EXIST);
  VERIFY(I2C_ERROR_TRANSMITTING_DATA);
  VERIFY(I2C_ERROR_RECEIVING_DATA);
  VERIFY(DDCCI_VCP_NOT_SUPPORTED);
  VERIFY(DDCCI_INVALID_DATA);
  VERIFY(DDCCI_MONITOR_RETURNED_INVALID_TIMING_STATUS_BYTE);
  VERIFY(DDCCI_INVALID_MESSAGE_COMMAND);
  VERIFY(DDCCI_INVALID_MESSAGE_LENGTH);
  VERIFY(DDCCI_INVALID_MESSAGE_CHECKSUM);
  VERIFY(INVALID_PHYSICAL_MONITOR_HANDLE);
  VERIFY(MONITOR_NO_LONGER_EXISTS);
}

static int destroyed[4], calls, sleeps, failures;
static DWORD error, external_count;
static BOOL partial;

static BOOL WINAPI enumerate(HDC dc, LPCRECT rect, MONITORENUMPROC cb, LPARAM data) {
  (void)rect;
  return cb((HMONITOR)1, dc, NULL, data) && cb((HMONITOR)2, dc, NULL, data);
}

static BOOL WINAPI info(HMONITOR m, MONITORINFO *mi) {
  wcscpy(((MONITORINFOEXW *)mi)->szDevice, m == (HMONITOR)1 ? L"panel" : L"desktop");
  return TRUE;
}

static int identity(const WCHAR *name, int index, win_identity *id) {
  id->technology = !wcscmp(name, L"panel") ? 11 : 5;
  wcscpy(id->friendly, L"Desk \u2605");
  if (external_count == 1 && !index) memcpy(id->edid, EDID_U3425WE, sizeof id->edid);
  return 1;
}

static BOOL WINAPI count(HMONITOR m, DWORD *n) {
  *n = m == (HMONITOR)1 ? 1 : external_count;
  return TRUE;
}

static BOOL WINAPI physical(HMONITOR m, DWORD n, PHYSICAL_MONITOR *p) {
  for (DWORD i = 0; i < n; i++) {
    p[i].hPhysicalMonitor = (HANDLE)((uintptr_t)m + i);
    if (partial && m == (HMONITOR)2) return FALSE;
  }
  return TRUE;
}

static BOOL WINAPI destroy(HANDLE h) {
  uintptr_t i = (uintptr_t)h;
  CHECK(i > 0 && i < 4);
  if (i < 4) CHECK_EQ(++destroyed[i], 1);
  return TRUE;
}

static DWORD WINAPI last_error(void) { return error; }
static void WINAPI delay(DWORD ms) { CHECK_EQ(ms, 50); sleeps++; }

static BOOL WINAPI get(HANDLE h, BYTE code, MC_VCP_CODE_TYPE *type, DWORD *value, DWORD *max) {
  CHECK(h == (HANDLE)2 && code == 16);
  *type = MC_SET_PARAMETER;
  *value = 60;
  *max = 100;
  return ++calls > failures;
}

static BOOL WINAPI set(HANDLE h, BYTE code, DWORD value) {
  CHECK(h == (HANDLE)2 && code == 16 && value == 72);
  return ++calls > failures;
}

static BOOL WINAPI length(HANDLE h, DWORD *n) {
  CHECK(h == (HANDLE)2);
  *n = sizeof "(prot(monitor))";
  return TRUE;
}

static BOOL WINAPI caps(HANDLE h, LPSTR buf, DWORD n) {
  CHECK(h == (HANDLE)2 && n == sizeof "(prot(monitor))");
  strcpy(buf, "(prot(monitor))");
  return ++calls > failures;
}

static const win_api api = {enumerate, info, count, physical, destroy, get, set, length,
                            caps, last_error, delay, WideCharToMultiByte, identity};

static void reset(DWORD n) {
  memset(destroyed, 0, sizeof destroyed);
  external_count = n;
  partial = FALSE;
  calls = sleeps = failures = 0;
  error = WINL_ERROR_GRAPHICS_I2C_ERROR_RECEIVING_DATA;
}

TEST(operations) {
  reset(1);
  ddc_display d = {0};
  CHECK_EQ(win_enumerate_with(&api, &d, 1), 1);
  CHECK_EQ(destroyed[1], 1);
  CHECK_EQ(destroyed[2], 0);
  CHECK_STR(d.info.name, "DELL U3425WE");
  CHECK_STR(d.info.key, "DEL-41537-1");
  CHECK(d.ops != NULL);
  if (!d.ops) return;
  ddc_vcp_value v;
  failures = 2;
  CHECK_EQ(d.ops->get_vcp(&d, 16, &v), DDC_OK);
  CHECK_EQ(calls, 3);
  CHECK_EQ(sleeps, 2);
  CHECK_EQ(v.code, 16);
  CHECK_EQ(v.type, 0);
  CHECK_EQ(v.current, 60);
  CHECK_EQ(v.max, 100);
  calls = sleeps = 0;
  failures = 4;
  CHECK_EQ(d.ops->set_vcp(&d, 16, 72), DDC_ERR_IO);
  CHECK_EQ(calls, 3);
  CHECK_EQ(sleeps, 2);
  calls = sleeps = 0;
  failures = 1;
  char buf[64];
  size_t n;
  CHECK_EQ(d.ops->read_caps(&d, buf, sizeof buf, &n), DDC_OK);
  CHECK_EQ(n, 15);
  CHECK_STR(buf, "(prot(monitor))");
  CHECK_EQ(sleeps, 1);
  calls = sleeps = 0;
  error = WINL_ERROR_GRAPHICS_DDCCI_VCP_NOT_SUPPORTED;
  CHECK_EQ(d.ops->get_vcp(&d, 16, &v), DDC_ERR_UNSUPPORTED);
  CHECK_EQ(calls, 1);
  CHECK_EQ(sleeps, 0);
  ddc_display_release(&d);
  CHECK_EQ(destroyed[2], 1);
}

TEST(handles) {
  ddc_display d = {0};
  reset(0);
  CHECK_EQ(win_enumerate_with(&api, &d, 1), 1);
  CHECK_STR(d.info.issue, "NO_PHYSICAL_MONITOR");
  CHECK_STR(d.info.name, "Desk \xe2\x98\x85");
  CHECK(d.ops == NULL);
  ddc_display_release(&d);
  CHECK_EQ(destroyed[1], 1);
  CHECK_EQ(destroyed[2], 0);
  reset(2);
  CHECK_EQ(win_enumerate_with(&api, &d, 1), 1);
  CHECK_EQ(destroyed[3], 1);
  ddc_display_release(&d);
  CHECK_EQ(destroyed[2], 1);
  reset(2);
  partial = TRUE;
  CHECK_EQ(win_enumerate_with(&api, &d, 1), 1);
  CHECK_STR(d.info.issue, "NO_PHYSICAL_MONITOR");
  CHECK_EQ(destroyed[2], 1);
  CHECK_EQ(destroyed[3], 0);
  ddc_display_release(&d);
}

int main(void) {
  RUN(sdk_values);
  RUN(operations);
  RUN(handles);
  return CHECK_SUMMARY();
}
