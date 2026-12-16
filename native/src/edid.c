/* EDID 1.3/1.4 base block parser: vendor, product, serial, year, name and serial text. */
#include "edid.h"

#include <string.h>

#define EDID_BLOCK 128

static const uint8_t EDID_HEADER[8] = {0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x00};

int edid_has_header(const uint8_t *buf, size_t len) {
  return buf && len >= sizeof EDID_HEADER && memcmp(buf, EDID_HEADER, sizeof EDID_HEADER) == 0;
}

/* Copies a descriptor's 13 text bytes: printable ASCII only, stops at 0x0A or 0x00,
 * trims trailing spaces. Always NUL-terminates. */
static void descriptor_text(const uint8_t *text, char *out, size_t cap) {
  size_t n = 0;
  for (size_t i = 0; i < 13; i++) {
    uint8_t c = text[i];
    if (c == 0x0A || c == 0x00) break;
    if (c < 0x20 || c > 0x7E) continue;
    if (n + 1 < cap) out[n++] = (char)c;
  }
  while (n > 0 && out[n - 1] == ' ') n--;
  out[n] = '\0';
}

int edid_parse(const uint8_t *buf, size_t len, edid_info *out) {
  if (!buf || !out || len < EDID_BLOCK || !edid_has_header(buf, len)) return -1;

  unsigned sum = 0;
  for (size_t i = 0; i < EDID_BLOCK; i++) sum += buf[i];
  if (sum % 256 != 0) return -1;

  edid_info e;
  memset(&e, 0, sizeof e);

  /* Bytes 8-9, big-endian: three 5-bit letters, 1 = 'A'. */
  unsigned v = ((unsigned)buf[8] << 8) | buf[9];
  e.vendor[0] = (char)('A' + ((v >> 10) & 0x1F) - 1);
  e.vendor[1] = (char)('A' + ((v >> 5) & 0x1F) - 1);
  e.vendor[2] = (char)('A' + (v & 0x1F) - 1);
  e.vendor[3] = '\0';

  e.product_id = (unsigned)buf[10] | ((unsigned)buf[11] << 8);
  e.serial = (unsigned)buf[12] | ((unsigned)buf[13] << 8) | ((unsigned)buf[14] << 16) |
             ((unsigned)buf[15] << 24);

  /* Byte 16 is the week (0xFF = byte 17 is a model year); byte 17 is years since 1990. */
  e.year = buf[17] ? 1990 + buf[17] : 0;

  /* Four 18-byte descriptors. A display descriptor starts 00 00 00 tag (a zero pixel
   * clock marks it as not a timing); its text is bytes 5-17. The first of each tag wins. */
  for (size_t off = 54; off <= 108; off += 18) {
    const uint8_t *d = buf + off;
    if (d[0] != 0 || d[1] != 0 || d[2] != 0) continue;
    if (d[3] == 0xFC && e.name[0] == '\0') descriptor_text(d + 5, e.name, sizeof e.name);
    else if (d[3] == 0xFF && e.serial_text[0] == '\0')
      descriptor_text(d + 5, e.serial_text, sizeof e.serial_text);
  }

  *out = e;
  return 0;
}
