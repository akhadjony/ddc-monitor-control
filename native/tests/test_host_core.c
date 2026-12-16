#include <string.h>

#include "check.h"
#include "host_core.h"

static json_value *send_request(host *h, const char *text, const char *error) {
  json_value *req = json_parse(text, strlen(text), NULL);
  CHECK(req != NULL);
  json_value *res = host_handle(h, req);
  json_free(req);
  CHECK(json_typeof(json_object_get(res, "ok")) == JSON_BOOL);
  CHECK_EQ(json_bool(json_object_get(res, "ok")), !error);
  if (error) {
    json_value *err = json_object_get(res, "error");
    CHECK_STR(json_string(json_object_get(err, "code"), NULL), error);
    json_free(res);
    return NULL;
  }
  return res;
}

static json_value *result(json_value *res) { return json_object_get(res, "result"); }

TEST(commands) {
  host *h = host_create("u3425we");
  json_value *r = send_request(h, "{\"cmd\":\"ping\",\"id\":\"abc\"}", NULL);
  CHECK_STR(json_string(json_object_get(r, "id"), NULL), "abc");
  CHECK_STR(json_string(json_object_get(result(r), "hostVersion"), NULL), HOST_VERSION);
  CHECK(json_bool(json_object_get(result(r), "mock")));
  json_free(r);

  r = send_request(h, "{\"cmd\":\"detect\",\"id\":{\"token\":42}}", NULL);
  CHECK_EQ(json_number(json_object_get(json_object_get(r, "id"), "token")), 42);
  json_value *list = json_object_get(result(r), "displays");
  CHECK_EQ(json_array_size(list), 1);
  json_value *d = json_array_get(list, 0);
  CHECK_STR(json_string(json_object_get(d, "key"), NULL), "MOCK-DEL-41537");
  CHECK(json_bool(json_object_get(d, "ddc")));
  json_free(r);

  const char *get = "{\"cmd\":\"get\",\"code\":16}";
  r = send_request(h, get, NULL);
  CHECK_EQ(json_number(json_object_get(result(r), "current")), 60);
  CHECK_EQ(json_number(json_object_get(result(r), "max")), 100);
  json_free(r);
  r = send_request(h, "{\"cmd\":\"set\",\"code\":16,\"value\":33,\"verify\":true}", NULL);
  CHECK(json_bool(json_object_get(result(r), "verified")));
  json_free(r);
  r = send_request(h, get, NULL);
  CHECK_EQ(json_number(json_object_get(result(r), "current")), 33);
  json_free(r);
  r = send_request(h, "{\"cmd\":\"set\",\"code\":223,\"value\":1,\"verify\":true}", NULL);
  CHECK_EQ(json_typeof(json_object_get(result(r), "verified")), JSON_BOOL);
  CHECK(!json_bool(json_object_get(result(r), "verified")));
  json_free(r);

  send_request(h, "{\"cmd\":\"get\",\"code\":300}", "BAD_ARGUMENT");
  send_request(h, "{\"cmd\":\"launch\"}", "UNKNOWN_COMMAND");
  send_request(h, "{}", "BAD_ARGUMENT");
  send_request(h, "{\"cmd\":\"get\",\"code\":16,\"display\":\"NOPE\"}", "NO_DISPLAY");
  for (int i = 0; i < 2; i++) {
    r = send_request(h, "{\"cmd\":\"capabilities\"}", NULL);
    CHECK_EQ(json_typeof(json_object_get(result(r), "cached")), JSON_BOOL);
    CHECK_EQ(json_bool(json_object_get(result(r), "cached")), i);
    json_free(r);
  }
  host_destroy(h);
}

TEST(invalid_requests_leave_brightness_unchanged) {
  host *h = host_create("u3425we");
  send_request(h, "{\"cmd\":\"set\\u0000x\",\"code\":16,\"value\":1}", "UNKNOWN_COMMAND");
  send_request(h, "{\"cmd\":\"set\",\"display\":\"MOCK-DEL-41537\\u0000x\",\"code\":16,\"value\":1}",
               "NO_DISPLAY");
  send_request(h, "{\"cmd\":\"set\",\"code\":16,\"value\":65536}", "BAD_ARGUMENT");
  send_request(h, "{\"cmd\":\"set\",\"code\":16,\"value\":-1}", "BAD_ARGUMENT");
  send_request(h, "{\"cmd\":\"set\",\"code\":16,\"value\":\"1\"}", "BAD_ARGUMENT");
  send_request(h, "{\"cmd\":\"getMany\",\"codes\":[16,null]}", "BAD_ARGUMENT");
  json_value *r = send_request(h, "{\"cmd\":\"get\",\"code\":16}", NULL);
  CHECK_EQ(json_number(json_object_get(result(r), "current")), 60);
  json_free(r);
  host_destroy(h);
}

TEST(other_profiles) {
  host *h = host_create("none");
  json_value *r = send_request(h, "{\"cmd\":\"detect\"}", NULL);
  CHECK_EQ(json_typeof(json_object_get(result(r), "displays")), JSON_ARRAY);
  CHECK_EQ(json_array_size(json_object_get(result(r), "displays")), 0);
  json_free(r);
  send_request(h, "{\"cmd\":\"get\",\"code\":16}", "NO_DISPLAY");
  host_destroy(h);

  h = host_create("noddc");
  r = send_request(h, "{\"cmd\":\"detect\"}", NULL);
  json_value *d = json_array_get(json_object_get(result(r), "displays"), 0);
  CHECK_EQ(json_typeof(json_object_get(d, "ddc")), JSON_BOOL);
  CHECK(!json_bool(json_object_get(d, "ddc")));
  json_free(r);
  host_destroy(h);
}

int main(void) {
  RUN(commands);
  RUN(invalid_requests_leave_brightness_unchanged);
  RUN(other_profiles);
  return CHECK_SUMMARY();
}
