#include "mock_monitor.h"

#include <stdio.h>
#include <string.h>

/* Captured from a real DELL U3425WE on 2026-12-09. */
static const char U3425WE_CAPS[] =
    "(prot(monitor)type(LCD)model(U3425WE)cmds(01 02 03 07 0C E3 F3)vcp(02 04 05 08 10 12 "
    "14(01 04 05 06 08 09 0B 0C) 16 18 1A 52 60(19 0F 11 ) 62 66(00F2) 67 68 87 AC AE B2 B6 "
    "C6 C8 C9 CA CC(02 0A 03 04 08 09 0D 06 ) D6(01 04 05) DC(00 03 05 ) DF E0 E1 E2(00 02 04 "
    "0C 0D 0F 10 11 13 0B 1A 1B 3D 14 ) E4(00 01) E5 E7(02 03) E8 E9(00 01 02 21 22 24 2B 2C "
    ") EA(FC F8 ) F0(09 0A A1 ) EE EF(00 01 0F) F1 F2 FD)mswhql(1)asset_eep(40)mccs_ver(2.1))";

typedef struct {
  uint8_t code;
  uint16_t current, max;
  uint8_t type, read_only;
} vcp_seed;

/* Values read from the real monitor; action codes (04/05/08) report 0. */
static const vcp_seed U3425WE_VCP[] = {
    {0x02, 1, 255, 1, 0},      {0x04, 0, 1, 1, 0},       {0x05, 0, 1, 1, 0},
    {0x08, 0, 1, 1, 0},        {0x10, 60, 100, 0, 0},    {0x12, 75, 100, 0, 0},
    {0x14, 5, 12, 0, 0},       {0x16, 100, 100, 0, 0},   {0x18, 100, 100, 0, 0},
    {0x1A, 100, 100, 0, 0},    {0x52, 0, 255, 1, 1},     {0x60, 0x0F0F, 0x1919, 0, 0},
    {0x62, 50, 100, 0, 0},     {0x66, 337, 0, 0, 1},     {0x67, 0, 65535, 0, 0},
    {0x68, 50, 65535, 0, 0},   {0x87, 50, 100, 0, 0},    {0xAC, 52128, 2, 0, 1},
    {0xAE, 12010, 65535, 0, 1}, {0xB2, 1, 1, 0, 1},      {0xB6, 3, 3, 0, 1},
    {0xC6, 17868, 65535, 0, 1}, {0xC8, 38921, 39, 0, 1}, {0xC9, 16642, 65535, 0, 1},
    {0xCA, 2, 2, 0, 0},        {0xCC, 2, 13, 0, 0},      {0xD6, 1, 5, 0, 0},
    {0xDC, 0, 5, 0, 0},        {0xDF, 513, 65535, 0, 1}, {0xE0, 0, 1, 0, 0},
    {0xE1, 0, 1, 0, 0},        {0xE2, 0, 255, 0, 0},     {0xE4, 0, 2, 0, 0},
    {0xE5, 0, 255, 0, 0},      {0xE7, 48128, 48128, 0, 0}, {0xE8, 25, 65535, 0, 0},
    {0xE9, 0, 255, 0, 0},      {0xEA, 65535, 65535, 0, 0}, {0xEE, 35856, 35856, 0, 0},
    {0xEF, 0, 255, 0, 0},      {0xF0, 0, 255, 0, 0},     {0xF1, 49418, 65535, 0, 0},
    {0xF2, 1024, 65535, 0, 0}, {0xFD, 98, 255, 0, 0},
};

void mock_monitor_init_u3425we(mock_monitor *m) {
  memset(m, 0, sizeof *m);
  m->ddc_enabled = 1;
  m->linked_presets = 1;
  m->caps_fragment = 26;
  snprintf(m->caps, sizeof m->caps, "%s", U3425WE_CAPS);
  for (size_t i = 0; i < sizeof U3425WE_VCP / sizeof U3425WE_VCP[0]; i++) {
    const vcp_seed *s = &U3425WE_VCP[i];
    mock_vcp *v = &m->vcp[s->code];
    v->supported = 1;
    v->current = s->current;
    v->max = s->max;
    v->type = s->type;
    v->read_only = s->read_only;
  }
}

void mock_monitor_init_no_ddc(mock_monitor *m) {
  memset(m, 0, sizeof *m);
  m->ddc_enabled = 0;
}

static void set_reply(mock_monitor *m, const uint8_t *payload, size_t n) {
  m->reply[0] = DDC_DISPLAY_ADDR;
  m->reply[1] = (uint8_t)(0x80 | n);
  memcpy(m->reply + 2, payload, n);
  m->reply[n + 2] = ddc_xor(DDC_REPLY_CHECKSUM_INIT, m->reply, n + 2);
  m->reply_len = n + 3;
}

static int mock_write(void *ctx, const uint8_t *pkt, size_t n) {
  mock_monitor *m = ctx;
  m->writes++;
  if (m->fail_next_writes) {
    m->fail_next_writes--;
    return -1;
  }
  m->reply_len = 0;
  if (!m->ddc_enabled) return 0; /* the bus accepts bytes but nobody answers */
  if (n < 3 || !(pkt[0] & 0x80)) return 0;
  size_t len = pkt[0] & 0x7F;
  if (len + 2 != n) return 0;
  if (ddc_xor(DDC_DISPLAY_ADDR ^ DDC_HOST_ADDR, pkt, len + 1) != pkt[len + 1]) return 0;

  const uint8_t *p = pkt + 1;
  if (p[0] == DDC_OP_GET_VCP && len == 2) {
    const mock_vcp *v = &m->vcp[p[1]];
    uint8_t r[8] = {DDC_OP_GET_VCP_REPLY, v->supported ? 0x00 : 0x01, p[1], v->type,
                    (uint8_t)(v->max >> 8), (uint8_t)(v->max & 0xFF),
                    (uint8_t)(v->current >> 8), (uint8_t)(v->current & 0xFF)};
    set_reply(m, r, sizeof r);
  } else if (p[0] == DDC_OP_SET_VCP && len == 4) {
    mock_vcp *v = &m->vcp[p[1]];
    m->sets++;
    if (v->supported && !v->read_only) {
      uint16_t value = (uint16_t)((p[2] << 8) | p[3]);
      if (v->max && value > v->max) value = v->max; /* real panels clamp */
      if (m->linked_presets && p[1] == 0xDC) {
        if (value != 0 && m->vcp[0xDC].current == 0) m->saved_color_preset = m->vcp[0x14].current;
        if (value != 0) m->vcp[0x14].current = 0x0C;
        else if (m->vcp[0xDC].current != 0 && m->saved_color_preset) m->vcp[0x14].current = m->saved_color_preset;
      } else if (m->linked_presets && p[1] == 0x14) {
        m->vcp[0xDC].current = 0;
      }
      v->current = value;
    }
  } else if (p[0] == DDC_OP_CAPS && len == 3) {
    size_t off = (size_t)((p[1] << 8) | p[2]);
    size_t total = strlen(m->caps);
    size_t take = off < total ? total - off : 0;
    if (take > m->caps_fragment) take = m->caps_fragment;
    uint8_t r[3 + 32];
    r[0] = DDC_OP_CAPS_REPLY;
    r[1] = p[1];
    r[2] = p[2];
    memcpy(r + 3, m->caps + off, take);
    set_reply(m, r, 3 + take);
  }
  return 0;
}

static int mock_read(void *ctx, uint8_t *buf, size_t n) {
  mock_monitor *m = ctx;
  m->reads++;
  memset(buf, 0, n);
  if (!m->ddc_enabled) return 0;
  if (m->corrupt_next_reads) {
    m->corrupt_next_reads--;
    for (size_t i = 0; i < n; i++) buf[i] = (uint8_t)(0xA5 ^ i);
    return 0;
  }
  if (m->busy_next_reads || m->reply_len == 0) {
    if (m->busy_next_reads) m->busy_next_reads--;
    const uint8_t null_msg[3] = {DDC_DISPLAY_ADDR, 0x80,
                                 DDC_REPLY_CHECKSUM_INIT ^ DDC_DISPLAY_ADDR ^ 0x80};
    memcpy(buf, null_msg, n < 3 ? n : 3);
    return 0;
  }
  memcpy(buf, m->reply, m->reply_len < n ? m->reply_len : n);
  return 0;
}

static void mock_sleep(void *ctx, unsigned us) {
  mock_monitor *m = ctx;
  m->slept_us += us;
}

ddc_transport mock_monitor_transport(mock_monitor *m) {
  ddc_transport t = {mock_write, mock_read, mock_sleep, m};
  return t;
}
