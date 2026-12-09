/*
 * DDC/CI wire protocol: packet building, checksums and reply parsing.
 * Pure functions with no I/O so they can be unit tested with captured bytes.
 *
 * Request bytes written to I2C address 0x37 with "data address" 0x51:
 *   [0x80 | n] [payload x n] [checksum]
 *   checksum = 0x6E ^ 0x51 ^ every preceding byte
 * Reply bytes read back from the display:
 *   [0x6E] [0x80 | len] [payload x len] [checksum]
 *   checksum = 0x50 ^ every preceding byte
 */
#ifndef DDC_PROTO_H
#define DDC_PROTO_H

#include <stddef.h>
#include <stdint.h>

#define DDC_I2C_ADDR 0x37
#define DDC_HOST_ADDR 0x51
#define DDC_DISPLAY_ADDR 0x6E
#define DDC_REPLY_CHECKSUM_INIT 0x50

#define DDC_OP_GET_VCP 0x01
#define DDC_OP_GET_VCP_REPLY 0x02
#define DDC_OP_SET_VCP 0x03
#define DDC_OP_CAPS 0xF3
#define DDC_OP_CAPS_REPLY 0xE3

#define DDC_MAX_PACKET 40
#define DDC_VCP_REPLY_LEN 11
#define DDC_CAPS_READ_LEN 40

typedef enum {
  DDC_OK = 0,
  DDC_ERR_UNSUPPORTED = 1, /* display replied: feature not supported */
  DDC_ERR_BUSY = 2,        /* display replied with a null message */
  DDC_ERR_CHECKSUM = 3,
  DDC_ERR_FORMAT = 4,
  DDC_ERR_MISMATCH = 5,    /* reply is for a different code / offset */
  DDC_ERR_IO = 6,          /* transport-level I2C failure */
  DDC_ERR_NO_DISPLAY = 7,
  DDC_ERR_ARG = 8
} ddc_status;

typedef struct {
  uint8_t code;
  uint8_t type; /* 0 = set parameter, 1 = momentary */
  uint16_t max;
  uint16_t current;
} ddc_vcp_value;

uint8_t ddc_xor(uint8_t init, const uint8_t *buf, size_t n);

/* Each builder returns the packet length, or 0 if `cap` is too small. */
size_t ddc_build_request(const uint8_t *payload, size_t n, uint8_t *out, size_t cap);
size_t ddc_build_get_vcp(uint8_t code, uint8_t *out, size_t cap);
size_t ddc_build_set_vcp(uint8_t code, uint16_t value, uint8_t *out, size_t cap);
size_t ddc_build_caps_request(uint16_t offset, uint8_t *out, size_t cap);

ddc_status ddc_parse_vcp_reply(const uint8_t *reply, size_t n, uint8_t code, ddc_vcp_value *out);

/* On success `*data` points into `reply` and `*len` is the fragment length (0 = end). */
ddc_status ddc_parse_caps_reply(const uint8_t *reply, size_t n, uint16_t offset,
                                const uint8_t **data, size_t *len);

const char *ddc_status_name(int status);

#endif
