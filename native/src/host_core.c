#include "host_core.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "display.h"
#include "mock_monitor.h"

typedef struct {
  char key[96];
  json_value *raw;
} caps_entry;

struct host {
  enum { REAL, U3425WE, NO_DDC, NONE } profile;
  mock_monitor monitor;
  ddc_display displays[DDC_MAX_DISPLAYS];
  int count, enumerated;
  int probe[DDC_MAX_DISPLAYS]; /* 0 unknown, 1 supported, -1 unavailable */
  caps_entry cache[DDC_MAX_DISPLAYS];
  unsigned next;
};

host *host_create(const char *profile) {
  host *h = calloc(1, sizeof *h);
  if (!h || !profile) return h;
  if (!strcmp(profile, "none")) h->profile = NONE;
  else if (!strcmp(profile, "noddc")) {
    h->profile = NO_DDC;
    mock_monitor_init_no_ddc(&h->monitor);
  } else {
    h->profile = U3425WE;
    mock_monitor_init_u3425we(&h->monitor);
  }
  return h;
}

static void release_displays(host *h) {
  for (int i = 0; i < h->count; i++) ddc_display_release(&h->displays[i]);
  memset(h->probe, 0, sizeof h->probe);
  h->count = 0;
}

void host_destroy(host *h) {
  if (!h) return;
  release_displays(h);
  for (int i = 0; i < DDC_MAX_DISPLAYS; i++) json_free(h->cache[i].raw);
  free(h);
}

static void enumerate_displays(host *h) {
  release_displays(h);
  h->enumerated = 1;
  if (h->profile == NONE) return;
  if (h->profile == REAL) {
    h->count = ddc_platform_enumerate(h->displays, DDC_MAX_DISPLAYS);
    return;
  }
  int tv = h->profile == NO_DDC;
  ddc_display *d = &h->displays[0];
  d->info = (ddc_display_info){.product_id = tv ? 1 : 41537, .serial = 1234,
                               .serial_text = "MOCK", .year = 2024};
  strcpy(d->info.name, tv ? "Generic HDMI TV" : "DELL U3425WE");
  strcpy(d->info.vendor, tv ? "GTV" : "DEL");
  snprintf(d->info.key, sizeof d->info.key, "MOCK-%s-%u", tv ? "GTV" : "DEL", d->info.product_id);
  d->ops = &DDC_RAW_DISPLAY_OPS;
  d->transport = mock_monitor_transport(&h->monitor);
  d->timing = DDC_FAST_TIMING;
  h->count = 1;
}

static int probe_display(host *h, int i) {
  ddc_display *d = &h->displays[i];
  if (d->info.issue[0] || !d->ops) return 0;
  if (!h->probe[i]) {
    ddc_vcp_value v;
    ddc_status s = d->ops->get_vcp(d, 0x10, &v);
    if (s != DDC_OK && s != DDC_ERR_UNSUPPORTED) s = d->ops->get_vcp(d, 0xdf, &v);
    h->probe[i] = s == DDC_OK || s == DDC_ERR_UNSUPPORTED ? 1 : -1;
  }
  return h->probe[i] > 0;
}

static json_value *response(int ok, json_value *value) {
  json_value *r = json_new_object();
  if (!r || json_object_set(r, "ok", json_new_bool(ok)) ||
      json_object_set(r, ok ? "result" : "error", value)) abort();
  return r;
}

static json_value *error_response(const char *code, const char *message) {
  json_value *err = json_new_object();
  json_object_set(err, "code", json_new_string(code));
  json_object_set(err, "message", json_new_string(message));
  return response(0, err);
}

static json_value *ddc_error(ddc_status s, uint8_t code) {
  const char *name = ddc_status_name(s);
  char msg[128];
  switch (s) {
    case DDC_ERR_UNSUPPORTED:
      snprintf(msg, sizeof msg, "Monitor does not support VCP 0x%02X", code);
      break;
    case DDC_ERR_IO: return error_response(name, "I2C transfer to the monitor failed");
    case DDC_ERR_BUSY: return error_response(name, "Monitor is busy and did not answer");
    default: snprintf(msg, sizeof msg, "No valid reply for VCP 0x%02X (%s)", code, name);
  }
  return error_response(name, msg);
}

static json_value *vcp_dict(const ddc_vcp_value *v) {
  json_value *obj = json_new_object();
  json_object_set(obj, "code", json_new_number(v->code));
  json_object_set(obj, "current", json_new_number(v->current));
  json_object_set(obj, "max", json_new_number(v->max));
  json_object_set(obj, "type", json_new_number(v->type));
  return obj;
}

// NSNumber intValue truncated fractional inputs. Check bounds before casting.
static int read_number(const json_value *v, int max) {
  if (json_typeof(v) == JSON_BOOL) return json_bool(v);
  double n = json_number(v);
  return json_typeof(v) == JSON_NUMBER && n > -1 && n < max + 1 ? (int)n : -1;
}

static int flag(const json_value *req, const char *key) {
  json_value *v = json_object_get(req, key);
  return json_bool(v) || json_number(v) != 0;
}

static ddc_display *resolve_display(host *h, const json_value *arg) {
  if (!h->enumerated) enumerate_displays(h);
  if (!h->count) return NULL;
  if (json_typeof(arg) == JSON_NULL) {
    for (int i = 0; i < h->count; i++)
      if (probe_display(h, i)) return &h->displays[i];
    return &h->displays[0];
  }
  size_t len;
  const char *key = json_string(arg, &len);
  if (key && len == strlen(key)) {
    for (int i = 0; i < h->count; i++)
      if (!strcmp(key, h->displays[i].info.key)) return &h->displays[i];
    return NULL;
  }
  int idx = read_number(arg, h->count - 1);
  return idx >= 0 && idx < h->count ? &h->displays[idx] : NULL;
}

static json_value *host_info(host *h) {
  json_value *result = json_new_object();
  json_object_set(result, "hostVersion", json_new_string(HOST_VERSION));
  json_object_set(result, "mock", json_new_bool(h->profile != REAL));
  json_object_set(result, "platform", json_new_string(ddc_platform_name()));
  return result;
}

static json_value *cmd_detect(host *h) {
  enumerate_displays(h);
  json_value *list = json_new_array();
  for (int i = 0; i < h->count; i++) {
    ddc_display_info *info = &h->displays[i].info;
    json_value *obj = json_new_object();
    json_object_set(obj, "index", json_new_number(i));
    json_object_set(obj, "key", json_new_string(info->key));
    json_object_set(obj, "name", json_new_string(info->name));
    json_object_set(obj, "vendor", json_new_string(info->vendor));
    json_object_set(obj, "productId", json_new_number(info->product_id));
    json_object_set(obj, "serial", json_new_number(info->serial));
    json_object_set(obj, "serialText", json_new_string(info->serial_text));
    json_object_set(obj, "year", json_new_number(info->year));
    json_object_set(obj, "ddc", json_new_bool(probe_display(h, i)));
    if (info->issue[0]) json_object_set(obj, "issue", json_new_string(info->issue));
    json_array_append(list, obj);
  }
  json_value *result = host_info(h);
  json_object_set(result, "displays", list);
  return response(1, result);
}

static json_value *cmd_capabilities(host *h, ddc_display *d, const json_value *req) {
  caps_entry *entry = NULL;
  for (int i = 0; i < DDC_MAX_DISPLAYS; i++) {
    if (h->cache[i].raw && !strcmp(h->cache[i].key, d->info.key)) entry = &h->cache[i];
  }
  int cached = entry && !flag(req, "refresh");
  if (!cached) {
    char buf[4096];
    size_t len = 0;
    ddc_status s = d->ops->read_caps(d, buf, sizeof buf, &len);
    if (s != DDC_OK) return ddc_error(s, DDC_OP_CAPS);
    if (!entry) entry = &h->cache[h->next++ % DDC_MAX_DISPLAYS];
    json_free(entry->raw);
    strcpy(entry->key, d->info.key);
    entry->raw = json_new_string_latin1(buf, len);
  }
  json_value *result = json_new_object();
  json_object_set(result, "raw", json_clone(entry->raw));
  json_object_set(result, "cached", json_new_bool(cached));
  return response(1, result);
}

static json_value *cmd_get_many(ddc_display *d, const json_value *codes) {
  if (json_typeof(codes) != JSON_ARRAY || json_array_size(codes) > 256)
    return error_response("BAD_ARGUMENT", "codes must be an array of at most 256 numbers");
  json_value *values = json_new_object();
  for (size_t i = 0; i < json_array_size(codes); i++) {
    int code = read_number(json_array_get(codes, i), 255);
    if (code < 0) {
      json_free(values);
      return error_response("BAD_ARGUMENT", "codes must be numbers 0-255");
    }
    ddc_vcp_value v;
    ddc_status s = d->ops->get_vcp(d, code, &v);
    json_value *item = s == DDC_OK ? vcp_dict(&v) : json_new_object();
    if (s != DDC_OK) json_object_set(item, "error", json_new_string(ddc_status_name(s)));
    char key[12];
    snprintf(key, sizeof key, "%d", code);
    json_object_set(values, key, item);
  }
  json_value *result = json_new_object();
  json_object_set(result, "values", values);
  return response(1, result);
}

static json_value *cmd_set(ddc_display *d, uint8_t code, const json_value *req) {
  int value = read_number(json_object_get(req, "value"), 65535);
  if (value < 0) return error_response("BAD_ARGUMENT", "value must be 0-65535");
  ddc_status s = d->ops->set_vcp(d, code, value);
  if (s != DDC_OK) return ddc_error(s, code);
  json_value *result = json_new_object();
  json_object_set(result, "code", json_new_number(code));
  json_object_set(result, "value", json_new_number(value));
  if (flag(req, "verify")) {
    ddc_vcp_value v = {0};
    int verified = 0;
    for (int attempt = 0; attempt < 2 && !verified; attempt++) {
      if (attempt) d->ops->set_vcp(d, code, value);
      if (d->ops->get_vcp(d, code, &v) == DDC_OK) verified = v.current == value;
    }
    json_object_set(result, "verified", json_new_bool(verified));
    json_object_set(result, "readback", vcp_dict(&v));
  }
  return response(1, result);
}

static json_value *handle(host *h, const json_value *req) {
  size_t len;
  const char *cmd = json_string(json_object_get(req, "cmd"), &len);
  if (!cmd) return error_response("BAD_ARGUMENT", "cmd is required");
  if (len == strlen(cmd)) {
    if (!strcmp(cmd, "ping")) return response(1, host_info(h));
    if (!strcmp(cmd, "detect")) return cmd_detect(h);
  }
  if (len != strlen(cmd) || (strcmp(cmd, "capabilities") && strcmp(cmd, "get") &&
                            strcmp(cmd, "getMany") && strcmp(cmd, "set"))) {
    const char prefix[] = "Unknown cmd: ";
    size_t n = sizeof prefix - 1 + len;
    char *msg = malloc(n);
    if (!msg) abort();
    memcpy(msg, prefix, sizeof prefix - 1);
    memcpy(msg + sizeof prefix - 1, cmd, len);
    json_value *err = json_new_object();
    json_object_set(err, "code", json_new_string("UNKNOWN_COMMAND"));
    json_object_set(err, "message", json_new_string_len(msg, n));
    free(msg);
    return response(0, err);
  }
  ddc_display *d = resolve_display(h, json_object_get(req, "display"));
  if (!d) return error_response("NO_DISPLAY", h->count ? "Requested display is not connected"
                                                      : "No external display found");
  if (d->info.issue[0] || !d->ops) return ddc_error(DDC_ERR_IO, 0);
  if (!strcmp(cmd, "capabilities")) return cmd_capabilities(h, d, req);
  if (!strcmp(cmd, "getMany")) return cmd_get_many(d, json_object_get(req, "codes"));
  int code = read_number(json_object_get(req, "code"), 255);
  if (code < 0) return error_response("BAD_ARGUMENT", "code must be 0-255");
  if (!strcmp(cmd, "set")) return cmd_set(d, code, req);
  ddc_vcp_value v;
  ddc_status s = d->ops->get_vcp(d, code, &v);
  return s == DDC_OK ? response(1, vcp_dict(&v)) : ddc_error(s, code);
}

json_value *host_handle(host *h, const json_value *req) {
  json_value *res = handle(h, req);
  json_value *id = json_object_get(req, "id");
  if (json_object_set(res, "id", id ? json_clone(id) : json_new_null())) abort();
  return res;
}
