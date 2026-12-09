/*
 * ddc-host: Chrome native-messaging host that controls external monitors over DDC/CI.
 *
 *   Native messaging (launched by Chrome):  ddc-host chrome-extension://<id>/
 *   Manual testing:                         ddc-host --cli detect | caps | get 10 12 | set 10 50
 *   Simulated monitor:                      ddc-host --mock[=u3425we|noddc|none] [--cli ...]
 *
 * Request:  {"id": 1, "cmd": "get", "display": "<key or index>", "code": 16}
 * Response: {"id": 1, "ok": true, "result": {...}}  or  {"id": 1, "ok": false, "error": {"code", "message"}}
 */
#import <Foundation/Foundation.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ddc.h"
#include "iokit_displays.h"
#include "mock_monitor.h"

#define HOST_VERSION @"1.0.0"
#define MAX_DISPLAYS 8
#define MAX_MESSAGE (64 * 1024)

typedef struct {
  ddc_display_info info;
  ddc_transport transport;
  mock_monitor *mock;
  int probed;
  int ddc_ok;
} host_display;

static host_display g_displays[MAX_DISPLAYS];
static int g_count = 0;
static int g_enumerated = 0;
static const char *g_mock = NULL; /* NULL = real hardware */
static ddc_timing g_timing;
static NSMutableDictionary<NSString *, NSString *> *g_caps_cache;
/* The simulated monitor lives for the whole process, like a real one keeps its settings
 * when the host re-enumerates displays. */
static mock_monitor g_mock_monitor;
static int g_mock_ready = 0;

static void release_displays(void) {
  for (int i = 0; i < g_count; i++) {
    if (!g_displays[i].mock) ddc_release_display(&g_displays[i].info);
  }
  memset(g_displays, 0, sizeof g_displays);
  g_count = 0;
}

static void enumerate_displays(void) {
  release_displays();
  if (g_mock) {
    if (strcmp(g_mock, "none") != 0) {
      host_display *d = &g_displays[0];
      int no_ddc = strcmp(g_mock, "noddc") == 0;
      if (!g_mock_ready) {
        if (no_ddc) mock_monitor_init_no_ddc(&g_mock_monitor);
        else mock_monitor_init_u3425we(&g_mock_monitor);
        g_mock_ready = 1;
      }
      d->mock = &g_mock_monitor;
      snprintf(d->info.name, sizeof d->info.name, "%s", no_ddc ? "Generic HDMI TV" : "DELL U3425WE");
      snprintf(d->info.vendor, sizeof d->info.vendor, "%s", no_ddc ? "GTV" : "DEL");
      d->info.product_id = no_ddc ? 1 : 41537;
      d->info.serial = 1234;
      snprintf(d->info.serial_text, sizeof d->info.serial_text, "MOCK");
      d->info.year = 2024;
      snprintf(d->info.key, sizeof d->info.key, "MOCK-%s-%u", d->info.vendor, d->info.product_id);
      d->transport = mock_monitor_transport(d->mock);
      g_count = 1;
    }
  } else {
    ddc_display_info found[MAX_DISPLAYS];
    int n = ddc_enumerate_displays(found, MAX_DISPLAYS);
    for (int i = 0; i < n; i++) {
      g_displays[i].info = found[i];
      g_displays[i].transport = iokit_transport(&g_displays[i].info);
    }
    g_count = n;
  }
  g_enumerated = 1;
}

static int probe_display(host_display *d) {
  if (d->probed) return d->ddc_ok;
  ddc_vcp_value v;
  ddc_status s = ddc_get_vcp(&d->transport, &g_timing, 0x10, &v);
  if (s != DDC_OK && s != DDC_ERR_UNSUPPORTED) s = ddc_get_vcp(&d->transport, &g_timing, 0xDF, &v);
  d->ddc_ok = (s == DDC_OK || s == DDC_ERR_UNSUPPORTED);
  d->probed = 1;
  return d->ddc_ok;
}

static NSDictionary *error_response(NSString *code, NSString *message) {
  return @{@"ok" : @NO, @"error" : @{@"code" : code, @"message" : message}};
}

static NSDictionary *ddc_error(ddc_status s, uint8_t code) {
  NSString *name = [NSString stringWithUTF8String:ddc_status_name(s)];
  NSString *msg;
  switch (s) {
    case DDC_ERR_UNSUPPORTED: msg = [NSString stringWithFormat:@"Monitor does not support VCP 0x%02X", code]; break;
    case DDC_ERR_IO: msg = @"I2C transfer to the monitor failed"; break;
    case DDC_ERR_BUSY: msg = @"Monitor is busy and did not answer"; break;
    default: msg = [NSString stringWithFormat:@"No valid reply for VCP 0x%02X (%@)", code, name]; break;
  }
  return error_response(name, msg);
}

static NSDictionary *ok_response(id result) { return @{@"ok" : @YES, @"result" : result ?: [NSNull null]}; }

static NSDictionary *vcp_dict(const ddc_vcp_value *v) {
  return @{@"code" : @(v->code), @"current" : @(v->current), @"max" : @(v->max), @"type" : @(v->type)};
}

/* Resolves the "display" argument (key string or index). Defaults to the first DDC-capable display. */
static host_display *resolve_display(id arg, NSDictionary **err) {
  if (!g_enumerated) enumerate_displays();
  if (g_count == 0) {
    *err = error_response(@"NO_DISPLAY", @"No external display found");
    return NULL;
  }
  if ([arg isKindOfClass:[NSNumber class]]) {
    int idx = [arg intValue];
    if (idx >= 0 && idx < g_count) return &g_displays[idx];
  } else if ([arg isKindOfClass:[NSString class]]) {
    for (int i = 0; i < g_count; i++)
      if (!strcmp(g_displays[i].info.key, [arg UTF8String])) return &g_displays[i];
  } else if (arg == nil || arg == [NSNull null]) {
    for (int i = 0; i < g_count; i++)
      if (probe_display(&g_displays[i])) return &g_displays[i];
    return &g_displays[0];
  }
  *err = error_response(@"NO_DISPLAY", @"Requested display is not connected");
  return NULL;
}

static BOOL read_code(NSDictionary *req, NSString *field, uint8_t *out) {
  id v = req[field];
  if (![v isKindOfClass:[NSNumber class]]) return NO;
  int n = [v intValue];
  if (n < 0 || n > 255) return NO;
  *out = (uint8_t)n;
  return YES;
}

static NSDictionary *cmd_detect(void) {
  enumerate_displays();
  NSMutableArray *list = [NSMutableArray array];
  for (int i = 0; i < g_count; i++) {
    host_display *d = &g_displays[i];
    int ok = probe_display(d);
    [list addObject:@{
      @"index" : @(i),
      @"key" : [NSString stringWithUTF8String:d->info.key],
      @"name" : [NSString stringWithUTF8String:d->info.name],
      @"vendor" : [NSString stringWithUTF8String:d->info.vendor],
      @"productId" : @(d->info.product_id),
      @"serial" : @(d->info.serial),
      @"serialText" : [NSString stringWithUTF8String:d->info.serial_text],
      @"year" : @(d->info.year),
      @"ddc" : (ok ? @YES : @NO),
    }];
  }
  return ok_response(@{@"displays" : list, @"hostVersion" : HOST_VERSION, @"mock" : (g_mock ? @YES : @NO)});
}

static NSDictionary *cmd_capabilities(NSDictionary *req) {
  NSDictionary *err = nil;
  host_display *d = resolve_display(req[@"display"], &err);
  if (!d) return err;
  NSString *key = [NSString stringWithUTF8String:d->info.key];
  BOOL refresh = [req[@"refresh"] boolValue];
  NSString *cached = refresh ? nil : g_caps_cache[key];
  if (cached) return ok_response(@{@"raw" : cached, @"cached" : @YES});
  char buf[4096];
  size_t len = 0;
  ddc_status s = ddc_read_caps(&d->transport, &g_timing, buf, sizeof buf, &len);
  if (s != DDC_OK) return ddc_error(s, DDC_OP_CAPS);
  NSString *raw = [[NSString alloc] initWithBytes:buf length:len encoding:NSISOLatin1StringEncoding];
  g_caps_cache[key] = raw;
  return ok_response(@{@"raw" : raw, @"cached" : @NO});
}

static NSDictionary *cmd_get(NSDictionary *req) {
  NSDictionary *err = nil;
  host_display *d = resolve_display(req[@"display"], &err);
  if (!d) return err;
  uint8_t code;
  if (!read_code(req, @"code", &code)) return error_response(@"BAD_ARGUMENT", @"code must be 0-255");
  ddc_vcp_value v;
  ddc_status s = ddc_get_vcp(&d->transport, &g_timing, code, &v);
  if (s != DDC_OK) return ddc_error(s, code);
  return ok_response(vcp_dict(&v));
}

static NSDictionary *cmd_get_many(NSDictionary *req) {
  NSDictionary *err = nil;
  host_display *d = resolve_display(req[@"display"], &err);
  if (!d) return err;
  NSArray *codes = req[@"codes"];
  if (![codes isKindOfClass:[NSArray class]] || codes.count > 256)
    return error_response(@"BAD_ARGUMENT", @"codes must be an array of at most 256 numbers");
  NSMutableDictionary *values = [NSMutableDictionary dictionary];
  for (id c in codes) {
    if (![c isKindOfClass:[NSNumber class]] || [c intValue] < 0 || [c intValue] > 255)
      return error_response(@"BAD_ARGUMENT", @"codes must be numbers 0-255");
    uint8_t code = (uint8_t)[c intValue];
    ddc_vcp_value v;
    ddc_status s = ddc_get_vcp(&d->transport, &g_timing, code, &v);
    NSString *k = [NSString stringWithFormat:@"%d", code];
    values[k] = s == DDC_OK ? vcp_dict(&v)
                            : @{@"error" : [NSString stringWithUTF8String:ddc_status_name(s)]};
  }
  return ok_response(@{@"values" : values});
}

static NSDictionary *cmd_set(NSDictionary *req) {
  NSDictionary *err = nil;
  host_display *d = resolve_display(req[@"display"], &err);
  if (!d) return err;
  uint8_t code;
  if (!read_code(req, @"code", &code)) return error_response(@"BAD_ARGUMENT", @"code must be 0-255");
  id val = req[@"value"];
  if (![val isKindOfClass:[NSNumber class]] || [val intValue] < 0 || [val intValue] > 0xFFFF)
    return error_response(@"BAD_ARGUMENT", @"value must be 0-65535");
  uint16_t value = (uint16_t)[val intValue];
  BOOL verify = [req[@"verify"] boolValue];

  ddc_status s = ddc_set_vcp(&d->transport, &g_timing, code, value);
  if (s != DDC_OK) return ddc_error(s, code);
  if (!verify) return ok_response(@{@"code" : @(code), @"value" : @(value)});

  /* Read back; one more write if the display did not take it the first time. */
  ddc_vcp_value v = {0};
  BOOL verified = NO;
  for (int attempt = 0; attempt < 2 && !verified; attempt++) {
    if (attempt) ddc_set_vcp(&d->transport, &g_timing, code, value);
    if (ddc_get_vcp(&d->transport, &g_timing, code, &v) == DDC_OK) verified = (v.current == value);
  }
  return ok_response(@{
    @"code" : @(code),
    @"value" : @(value),
    @"verified" : (verified ? @YES : @NO),
    @"readback" : vcp_dict(&v),
  });
}

static NSDictionary *handle(NSDictionary *req) {
  NSString *cmd = req[@"cmd"];
  NSDictionary *res;
  if (![cmd isKindOfClass:[NSString class]]) res = error_response(@"BAD_ARGUMENT", @"cmd is required");
  else if ([cmd isEqualToString:@"ping"]) res = ok_response(@{@"hostVersion" : HOST_VERSION, @"mock" : (g_mock ? @YES : @NO)});
  else if ([cmd isEqualToString:@"detect"]) res = cmd_detect();
  else if ([cmd isEqualToString:@"capabilities"]) res = cmd_capabilities(req);
  else if ([cmd isEqualToString:@"get"]) res = cmd_get(req);
  else if ([cmd isEqualToString:@"getMany"]) res = cmd_get_many(req);
  else if ([cmd isEqualToString:@"set"]) res = cmd_set(req);
  else res = error_response(@"UNKNOWN_COMMAND", [NSString stringWithFormat:@"Unknown cmd: %@", cmd]);
  NSMutableDictionary *out = [res mutableCopy];
  out[@"id"] = req[@"id"] ?: [NSNull null];
  return out;
}

/* ---- native messaging framing ---- */

static BOOL read_exact(void *buf, size_t n) { return fread(buf, 1, n, stdin) == n; }

static void write_message(NSDictionary *msg) {
  NSData *json = [NSJSONSerialization dataWithJSONObject:msg options:0 error:nil];
  if (!json) json = [@"{\"ok\":false,\"error\":{\"code\":\"INTERNAL\",\"message\":\"encode failed\"}}"
      dataUsingEncoding:NSUTF8StringEncoding];
  uint32_t len = (uint32_t)json.length;
  fwrite(&len, sizeof len, 1, stdout);
  fwrite(json.bytes, 1, len, stdout);
  fflush(stdout);
}

static int run_native_messaging(void) {
  for (;;) {
    @autoreleasepool {
      uint32_t len = 0;
      if (!read_exact(&len, sizeof len)) return 0; /* Chrome closed the port */
      if (len == 0 || len > MAX_MESSAGE) {
        write_message(error_response(@"BAD_MESSAGE", @"Message size out of range"));
        return 1; /* framing is lost; let Chrome reconnect */
      }
      NSMutableData *data = [NSMutableData dataWithLength:len];
      if (!read_exact(data.mutableBytes, len)) return 1;
      id req = [NSJSONSerialization JSONObjectWithData:data options:0 error:nil];
      if (![req isKindOfClass:[NSDictionary class]]) {
        write_message(@{@"id" : [NSNull null], @"ok" : @NO,
                        @"error" : @{@"code" : @"BAD_MESSAGE", @"message" : @"Expected a JSON object"}});
        continue;
      }
      write_message(handle(req));
    }
  }
}

static int parse_int(const char *s, int *out) {
  char *end = NULL;
  long v = strtol(s, &end, 0);
  if (!s[0] || *end) {
    v = strtol(s, &end, 16); /* allow bare hex such as "10" or "DC" */
    if (*end) return 0;
  }
  *out = (int)v;
  return 1;
}

/* Bare numbers in CLI codes are treated as hex (VCP codes are always written in hex). */
static int parse_code(const char *s, int *out) {
  char *end = NULL;
  long v = strtol(s, &end, 16);
  if (!s[0] || *end || v < 0 || v > 255) return 0;
  *out = (int)v;
  return 1;
}

static int run_cli(int argc, char **argv) {
  if (argc < 1) {
    fprintf(stderr, "usage: ddc-host [--mock[=profile]] --cli detect|caps|get <hex>...|set <hex> <value> [--verify]\n");
    return 2;
  }
  NSMutableDictionary *req = [NSMutableDictionary dictionaryWithObject:@1 forKey:@"id"];
  const char *cmd = argv[0];
  if (!strcmp(cmd, "detect")) req[@"cmd"] = @"detect";
  else if (!strcmp(cmd, "caps")) req[@"cmd"] = @"capabilities";
  else if (!strcmp(cmd, "get") && argc >= 2) {
    NSMutableArray *codes = [NSMutableArray array];
    for (int i = 1; i < argc; i++) {
      int c;
      if (!parse_code(argv[i], &c)) { fprintf(stderr, "bad code %s\n", argv[i]); return 2; }
      [codes addObject:@(c)];
    }
    req[@"cmd"] = @"getMany";
    req[@"codes"] = codes;
  } else if (!strcmp(cmd, "set") && argc >= 3) {
    int c, v;
    if (!parse_code(argv[1], &c) || !parse_int(argv[2], &v)) { fprintf(stderr, "bad arguments\n"); return 2; }
    req[@"cmd"] = @"set";
    req[@"code"] = @(c);
    req[@"value"] = @(v);
    req[@"verify"] = @(argc >= 4 && !strcmp(argv[3], "--verify"));
  } else {
    fprintf(stderr, "unknown command\n");
    return 2;
  }
  NSDictionary *res = handle(req);
  NSData *json = [NSJSONSerialization dataWithJSONObject:res
                                                 options:NSJSONWritingPrettyPrinted | NSJSONWritingSortedKeys
                                                   error:nil];
  fwrite(json.bytes, 1, json.length, stdout);
  fputc('\n', stdout);
  return [res[@"ok"] boolValue] ? 0 : 1;
}

int main(int argc, char **argv) {
  @autoreleasepool {
    g_caps_cache = [NSMutableDictionary dictionary];
    int cli_at = -1;
    for (int i = 1; i < argc; i++) {
      if (!strcmp(argv[i], "--mock")) g_mock = "u3425we";
      else if (!strncmp(argv[i], "--mock=", 7)) g_mock = argv[i] + 7;
      else if (!strcmp(argv[i], "--cli")) { cli_at = i + 1; break; }
      /* Chrome passes the caller origin (and on Windows a window handle); ignore anything else. */
    }
    g_timing = g_mock ? DDC_FAST_TIMING : DDC_DEFAULT_TIMING;
    int rc = cli_at >= 0 ? run_cli(argc - cli_at, argv + cli_at) : run_native_messaging();
    release_displays();
    return rc;
  }
}
