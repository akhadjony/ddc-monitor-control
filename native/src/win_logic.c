#include "win_logic.h"

#include <ctype.h>
#include <string.h>

ddc_status winl_map_error(unsigned long err) {
  switch (err) {
    case WINL_ERROR_GRAPHICS_DDCCI_VCP_NOT_SUPPORTED: return DDC_ERR_UNSUPPORTED;
    case WINL_ERROR_GRAPHICS_DDCCI_INVALID_MESSAGE_CHECKSUM: return DDC_ERR_CHECKSUM;
    case WINL_ERROR_GRAPHICS_DDCCI_INVALID_DATA:
    case WINL_ERROR_GRAPHICS_DDCCI_MONITOR_RETURNED_INVALID_TIMING_STATUS_BYTE:
    case WINL_ERROR_GRAPHICS_DDCCI_INVALID_MESSAGE_COMMAND:
    case WINL_ERROR_GRAPHICS_DDCCI_INVALID_MESSAGE_LENGTH: return DDC_ERR_FORMAT;
    case WINL_ERROR_GRAPHICS_INVALID_PHYSICAL_MONITOR_HANDLE:
    case WINL_ERROR_GRAPHICS_MONITOR_NO_LONGER_EXISTS: return DDC_ERR_NO_DISPLAY;
    default: return DDC_ERR_IO;
  }
}

int winl_should_retry(ddc_status s) {
  return s == DDC_ERR_IO || s == DDC_ERR_CHECKSUM || s == DDC_ERR_FORMAT || s == DDC_ERR_BUSY;
}

uint8_t winl_vcp_type(int mc_type) { return mc_type == 0; }

int winl_is_internal_output(unsigned long t) {
  return t == 0x80000000UL || t == 6 || t == 11 || t == 13;
}

static char lower_ascii(char c) {
  return c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c;
}

int winl_path_equal(const char *a, const char *b) {
  while (*a && lower_ascii(*a) == lower_ascii(*b)) {
    a++;
    b++;
  }
  return *a == *b;
}

size_t winl_clean_caps(const char *reply, size_t reply_len, char *buf, size_t cap) {
  if (!cap) return 0;
  size_t n = 0;
  while (n < reply_len && n < cap - 1 && reply[n]) n++;
  while (n && isspace((unsigned char)reply[n - 1])) n--;
  if (n) memmove(buf, reply, n);
  buf[n] = 0;
  return n;
}
