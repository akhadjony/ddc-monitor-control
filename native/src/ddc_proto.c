#include "ddc_proto.h"

#include <string.h>

uint8_t ddc_xor(uint8_t init, const uint8_t *buf, size_t n) {
  uint8_t c = init;
  for (size_t i = 0; i < n; i++) c ^= buf[i];
  return c;
}

size_t ddc_build_request(const uint8_t *payload, size_t n, uint8_t *out, size_t cap) {
  if (!payload || !out || n == 0 || n > 0x7F || n + 2 > cap) return 0;
  out[0] = (uint8_t)(0x80 | n);
  memcpy(out + 1, payload, n);
  out[n + 1] = ddc_xor(DDC_DISPLAY_ADDR ^ DDC_HOST_ADDR, out, n + 1);
  return n + 2;
}

size_t ddc_build_get_vcp(uint8_t code, uint8_t *out, size_t cap) {
  const uint8_t p[2] = {DDC_OP_GET_VCP, code};
  return ddc_build_request(p, sizeof p, out, cap);
}

size_t ddc_build_set_vcp(uint8_t code, uint16_t value, uint8_t *out, size_t cap) {
  const uint8_t p[4] = {DDC_OP_SET_VCP, code, (uint8_t)(value >> 8), (uint8_t)(value & 0xFF)};
  return ddc_build_request(p, sizeof p, out, cap);
}

size_t ddc_build_caps_request(uint16_t offset, uint8_t *out, size_t cap) {
  const uint8_t p[3] = {DDC_OP_CAPS, (uint8_t)(offset >> 8), (uint8_t)(offset & 0xFF)};
  return ddc_build_request(p, sizeof p, out, cap);
}

/* Validates the envelope and checksum; returns payload length through *len. */
static ddc_status check_envelope(const uint8_t *r, size_t n, size_t *len) {
  if (!r || n < 3) return DDC_ERR_FORMAT;
  if (r[0] != DDC_DISPLAY_ADDR || !(r[1] & 0x80)) return DDC_ERR_FORMAT;
  size_t l = r[1] & 0x7F;
  if (l + 3 > n) return DDC_ERR_FORMAT;
  if (ddc_xor(DDC_REPLY_CHECKSUM_INIT, r, l + 2) != r[l + 2]) return DDC_ERR_CHECKSUM;
  if (l == 0) return DDC_ERR_BUSY;
  *len = l;
  return DDC_OK;
}

ddc_status ddc_parse_vcp_reply(const uint8_t *r, size_t n, uint8_t code, ddc_vcp_value *out) {
  size_t len = 0;
  ddc_status s = check_envelope(r, n, &len);
  if (s != DDC_OK) return s;
  if (len != 8 || r[2] != DDC_OP_GET_VCP_REPLY) return DDC_ERR_FORMAT;
  if (r[4] != code) return DDC_ERR_MISMATCH;
  if (r[3] == 0x01) return DDC_ERR_UNSUPPORTED;
  if (r[3] != 0x00) return DDC_ERR_FORMAT;
  if (out) {
    out->code = r[4];
    out->type = r[5];
    out->max = (uint16_t)((r[6] << 8) | r[7]);
    out->current = (uint16_t)((r[8] << 8) | r[9]);
  }
  return DDC_OK;
}

ddc_status ddc_parse_caps_reply(const uint8_t *r, size_t n, uint16_t offset,
                                const uint8_t **data, size_t *len) {
  size_t l = 0;
  ddc_status s = check_envelope(r, n, &l);
  if (s != DDC_OK) return s;
  if (l < 3 || r[2] != DDC_OP_CAPS_REPLY) return DDC_ERR_FORMAT;
  if ((uint16_t)((r[3] << 8) | r[4]) != offset) return DDC_ERR_MISMATCH;
  if (data) *data = r + 5;
  if (len) *len = l - 3;
  return DDC_OK;
}

const char *ddc_status_name(int status) {
  switch (status) {
    case DDC_OK: return "OK";
    case DDC_ERR_UNSUPPORTED: return "UNSUPPORTED";
    case DDC_ERR_BUSY: return "BUSY";
    case DDC_ERR_CHECKSUM: return "CHECKSUM";
    case DDC_ERR_FORMAT: return "BAD_REPLY";
    case DDC_ERR_MISMATCH: return "MISMATCH";
    case DDC_ERR_IO: return "IO";
    case DDC_ERR_NO_DISPLAY: return "NO_DISPLAY";
    case DDC_ERR_ARG: return "BAD_ARGUMENT";
    default: return "UNKNOWN";
  }
}
