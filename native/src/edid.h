/* EDID 1.3/1.4 base block (128 bytes): the identity fields the helper shows. */
#ifndef EDID_H
#define EDID_H

#include <stddef.h>
#include <stdint.h>

typedef struct {
  char vendor[4];        /* PNP id, e.g. "DEL" */
  unsigned product_id;   /* bytes 10-11, little-endian */
  unsigned serial;       /* bytes 12-15, little-endian */
  int year;              /* 1990 + byte 17 (also when byte 16 is 0xFF = model year); 0 if byte 17 is 0 */
  char name[64];         /* display descriptor 0xFC, ends at 0x0A, trailing spaces trimmed */
  char serial_text[32];  /* display descriptor 0xFF, same trimming */
} edid_info;

/* 1 if buf starts with the EDID header 00 FF FF FF FF FF FF 00. */
int edid_has_header(const uint8_t *buf, size_t len);
/* 0 on success; -1 if len < 128, the header is wrong or the base-block checksum fails. */
int edid_parse(const uint8_t *buf, size_t len, edid_info *out);

#endif
