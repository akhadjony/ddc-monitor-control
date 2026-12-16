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
#include "host_core.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

static int write_frame(const char *data, uint32_t len) {
  return fwrite(&len, sizeof len, 1, stdout) == 1 && fwrite(data, 1, len, stdout) == len &&
         fflush(stdout) == 0;
}

static int run_native_messaging(host *h) {
  static const char bad_length[] =
    "{\"ok\":false,\"error\":{\"code\":\"BAD_MESSAGE\",\"message\":\"Message size out of range\"}}";
  static const char bad_json[] =
    "{\"id\":null,\"ok\":false,\"error\":{\"code\":\"BAD_MESSAGE\",\"message\":\"Expected a JSON object\"}}";
  char data[65536];
  for (;;) {
    uint32_t len;
    size_t n = fread(&len, 1, sizeof len, stdin);
    if (!n && feof(stdin)) return 0;
    if (n != sizeof len) return 1;
    if (!len || len > sizeof data) {
      write_frame(bad_length, sizeof bad_length - 1);
      return 1;
    }
    if (fread(data, 1, len, stdin) != len) return 1;
    json_value *req = json_parse(data, len, NULL);
    if (json_typeof(req) != JSON_OBJECT) {
      json_free(req);
      if (!write_frame(bad_json, sizeof bad_json - 1)) return 1;
      continue;
    }
    json_value *res = host_handle(h, req);
    json_free(req);
    char *out = json_write(res, 0, &n);
    json_free(res);
    int ok = out && write_frame(out, (uint32_t)n);
    free(out);
    if (!ok) return 1;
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

static int cli_request(json_value *req, int argc, char **argv) {
  if (argc < 1) {
    fprintf(stderr, "usage: ddc-host [--mock[=profile]] --cli detect|caps|get <hex>...|set <hex> <value> [--verify]\n");
    return 0;
  }
  json_object_set(req, "id", json_new_number(1));
  const char *cmd = argv[0];
  if (!strcmp(cmd, "detect")) json_object_set(req, "cmd", json_new_string("detect"));
  else if (!strcmp(cmd, "caps")) json_object_set(req, "cmd", json_new_string("capabilities"));
  else if (!strcmp(cmd, "get") && argc >= 2) {
    json_value *codes = json_new_array();
    for (int i = 1; i < argc; i++) {
      int c;
      if (!parse_code(argv[i], &c)) {
        fprintf(stderr, "bad code %s\n", argv[i]);
        json_free(codes);
        return 0;
      }
      json_array_append(codes, json_new_number(c));
    }
    json_object_set(req, "cmd", json_new_string("getMany"));
    json_object_set(req, "codes", codes);
  } else if (!strcmp(cmd, "set") && argc >= 3) {
    int c, v;
    if (!parse_code(argv[1], &c) || !parse_int(argv[2], &v)) {
      fprintf(stderr, "bad arguments\n");
      return 0;
    }
    json_object_set(req, "cmd", json_new_string("set"));
    json_object_set(req, "code", json_new_number(c));
    json_object_set(req, "value", json_new_number(v));
    json_object_set(req, "verify", json_new_bool(argc >= 4 && !strcmp(argv[3], "--verify")));
  } else {
    fprintf(stderr, "unknown command\n");
    return 0;
  }
  return 1;
}

static int run_cli(host *h, int argc, char **argv) {
  json_value *req = json_new_object();
  if (!cli_request(req, argc, argv)) {
    json_free(req);
    return 2;
  }
  json_value *res = host_handle(h, req);
  json_free(req);
  char *out = json_write(res, 1, NULL);
  int ok = json_bool(json_object_get(res, "ok"));
  json_free(res);
  if (!out) return 1;
  puts(out);
  free(out);
  return ok ? 0 : 1;
}

int main(int argc, char **argv) {
#ifdef _WIN32
  _setmode(_fileno(stdin), _O_BINARY);
  _setmode(_fileno(stdout), _O_BINARY);
#endif
  const char *mock = NULL;
  int cli_at = -1;
  for (int i = 1; i < argc; i++) {
    if (!strcmp(argv[i], "--mock")) mock = "u3425we";
    else if (!strncmp(argv[i], "--mock=", 7)) mock = argv[i] + 7;
    else if (!strcmp(argv[i], "--cli")) { cli_at = i + 1; break; }
  }
  host *h = host_create(mock);
  if (!h) return 1;
  int rc = cli_at >= 0 ? run_cli(h, argc - cli_at, argv + cli_at) : run_native_messaging(h);
  host_destroy(h);
  return rc;
}
