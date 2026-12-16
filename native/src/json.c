#include "json.h"

#include <limits.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
  char *key;
  size_t len;
  json_value *value;
} entry;

struct json_value {
  json_type type;
  size_t len;
  union {
    double number;
    char *str;
    entry *items;
  };
};

static json_value *create(json_type type) {
  json_value *v = calloc(1, sizeof *v);
  if (v) v->type = type;
  return v;
}

json_value *json_new_null(void) { return create(JSON_NULL); }
json_value *json_new_array(void) { return create(JSON_ARRAY); }
json_value *json_new_object(void) { return create(JSON_OBJECT); }

json_value *json_new_number(double n) {
  if (!isfinite(n)) return NULL;
  json_value *v = create(JSON_NUMBER);
  if (v) v->number = n;
  return v;
}

json_value *json_new_bool(int b) {
  json_value *v = json_new_number(!!b);
  if (v) v->type = JSON_BOOL;
  return v;
}

static char *copy(const char *s, size_t n) {
  if (n == SIZE_MAX) return NULL;
  char *p = malloc(n + 1);
  if (p) {
    memcpy(p, s, n);
    p[n] = 0;
  }
  return p;
}

json_value *json_new_string_len(const char *s, size_t n) {
  json_value *v = create(JSON_STRING);
  if (!v) return NULL;
  v->str = copy(s, n);
  if (!v->str) { free(v); return NULL; }
  v->len = n;
  return v;
}

json_value *json_new_string(const char *s) { return json_new_string_len(s, strlen(s)); }

void json_free(json_value *v) {
  if (!v) return;
  if (v->type == JSON_STRING) free(v->str);
  if (v->type == JSON_ARRAY || v->type == JSON_OBJECT) {
    for (size_t i = 0; i < v->len; i++) {
      free(v->items[i].key);
      json_free(v->items[i].value);
    }
    free(v->items);
  }
  free(v);
}

json_type json_typeof(const json_value *v) { return v ? v->type : JSON_NULL; }
int json_bool(const json_value *v) { return json_typeof(v) == JSON_BOOL && v->number; }
double json_number(const json_value *v) { return json_typeof(v) == JSON_NUMBER ? v->number : 0; }

int json_integer(const json_value *v, long min, long max, long *out) {
  if (json_typeof(v) != JSON_NUMBER) return 0;
  double x = v->number;
  if (x < LONG_MIN || x >= -(double)LONG_MIN) return 0;
  long n = (long)x;
  if (x != n || n < min || n > max) return 0;
  *out = n;
  return 1;
}

const char *json_string(const json_value *v, size_t *len) {
  if (json_typeof(v) != JSON_STRING) return NULL;
  if (len) *len = v->len;
  return v->str;
}

size_t json_array_size(const json_value *v) { return json_typeof(v) == JSON_ARRAY ? v->len : 0; }
size_t json_object_size(const json_value *v) { return json_typeof(v) == JSON_OBJECT ? v->len : 0; }
json_value *json_array_get(const json_value *v, size_t i) {
  return i < json_array_size(v) ? v->items[i].value : NULL;
}
const char *json_object_key(const json_value *v, size_t i) {
  return i < json_object_size(v) ? v->items[i].key : NULL;
}
json_value *json_object_value(const json_value *v, size_t i) {
  return i < json_object_size(v) ? v->items[i].value : NULL;
}

static entry *find(const json_value *v, const char *key, size_t n) {
  for (size_t i = 0; i < json_object_size(v); i++) {
    entry *e = &v->items[i];
    if (e->len == n && !memcmp(e->key, key, n)) return e;
  }
  return NULL;
}

json_value *json_object_get(const json_value *v, const char *key) {
  entry *e = find(v, key, strlen(key));
  return e ? e->value : NULL;
}

static int insert(json_value *v, const char *key, size_t n, json_value *item) {
  if (!item || json_typeof(v) != (key ? JSON_OBJECT : JSON_ARRAY)) goto fail;
  entry *e = key ? find(v, key, n) : NULL;
  if (e) {
    json_free(e->value);
    e->value = item;
    return 0;
  }
  // Double capacity at powers of two.
  if (!(v->len & (v->len - 1))) {
    if (v->len > SIZE_MAX / sizeof(entry) / 2) goto fail;
    entry *items = realloc(v->items, (v->len ? 2 * v->len : 1) * sizeof(entry));
    if (!items) goto fail;
    v->items = items;
  }
  char *k = key ? copy(key, n) : NULL;
  if (key && !k) goto fail;
  v->items[v->len++] = (entry){k, n, item};
  return 0;
fail:
  json_free(item);
  return -1;
}

int json_object_set(json_value *v, const char *key, json_value *item) {
  return insert(v, key, strlen(key), item);
}
int json_array_append(json_value *v, json_value *item) { return insert(v, NULL, 0, item); }

json_value *json_clone(const json_value *v) {
  if (!v) return NULL;
  if (v->type == JSON_STRING) return json_new_string_len(v->str, v->len);
  json_value *out = create(v->type);
  if (!out) return NULL;
  if (v->type == JSON_NUMBER || v->type == JSON_BOOL) out->number = v->number;
  for (size_t i = 0; i < v->len; i++) {
    entry *e = &v->items[i];
    if (insert(out, e->key, e->len, json_clone(e->value))) {
      json_free(out);
      return NULL;
    }
  }
  return out;
}

typedef struct { char *data; size_t len, cap; int failed; } buffer;

static void put(buffer *b, char c) {
  if (b->failed) return;
  if (b->len == b->cap) {
    size_t cap = b->cap ? b->cap * 2 : 32;
    char *p = cap ? realloc(b->data, cap) : NULL;
    if (!p) { b->failed = 1; return; }
    b->data = p;
    b->cap = cap;
  }
  b->data[b->len++] = c;
}

static void encode(buffer *b, unsigned cp) {
  if (cp < 128) { put(b, cp); return; }
  if (cp < 2048) put(b, 0xc0 | (cp >> 6));
  else {
    if (cp < 65536) put(b, 0xe0 | (cp >> 12));
    else {
      put(b, 0xf0 | (cp >> 18));
      put(b, 0x80 | ((cp >> 12) & 63));
    }
    put(b, 0x80 | ((cp >> 6) & 63));
  }
  put(b, 0x80 | (cp & 63));
}

static json_value *finish_string(buffer *b) {
  put(b, 0);
  json_value *v = b->failed ? NULL : create(JSON_STRING);
  if (!v) free(b->data);
  else {
    v->str = b->data;
    v->len = b->len - 1;
  }
  return v;
}

json_value *json_new_string_latin1(const char *bytes, size_t n) {
  buffer b = {0};
  for (size_t i = 0; i < n; i++) encode(&b, (unsigned char)bytes[i]);
  return finish_string(&b);
}

typedef struct { const unsigned char *p, *end; } parser;

static int take(parser *r, unsigned char c) {
  if (r->p == r->end || *r->p != c) return 0;
  r->p++;
  return 1;
}

static void space(parser *r) {
  while (take(r, ' ') || take(r, '\t') || take(r, '\n') || take(r, '\r')) {}
}

static int hex4(parser *r) {
  int n = 0;
  for (int i = 0; i < 4; i++) {
    if (r->p == r->end) return -1;
    int c = *r->p++;
    if (c >= '0' && c <= '9') n = n * 16 + c - '0';
    else if ((c | 32) >= 'a' && (c | 32) <= 'f') n = n * 16 + (c | 32) - 'a' + 10;
    else return -1;
  }
  return n;
}

static int escape(parser *r, buffer *b) {
  if (take(r, 'u')) {
    int cp = hex4(r);
    if (cp < 0 || (cp >= 0xdc00 && cp <= 0xdfff)) return 0;
    if (cp >= 0xd800 && cp <= 0xdbff) {
      if (!take(r, '\\') || !take(r, 'u')) return 0;
      int lo = hex4(r);
      if (lo < 0xdc00 || lo > 0xdfff) return 0;
      cp = 65536 + (cp - 0xd800) * 1024 + lo - 0xdc00;
    }
    encode(b, cp);
    return 1;
  }
  const char *codes = "\"\\/bfnrt";
  if (r->p == r->end || !*r->p) return 0;
  const char *code = strchr(codes, *r->p++);
  if (!code) return 0;
  put(b, "\"\\/\b\f\n\r\t"[code - codes]);
  return 1;
}

static json_value *parse_string(parser *r) {
  if (!take(r, '"')) return NULL;
  buffer b = {0};
  while (r->p < r->end) {
    unsigned c = *r->p++;
    if (c == '"') return finish_string(&b);
    if (c < 32) break;
    if (c == '\\') {
      if (!escape(r, &b)) break;
    } else if (c < 128) put(&b, c);
    else {
      if (c < 0xc2 || c > 0xf4) break;
      int count = c < 0xe0 ? 1 : c < 0xf0 ? 2 : 3;
      unsigned cp = c & (63 >> count);
      for (int i = 0; i < count; i++) {
        if (r->p == r->end || (*r->p & 0xc0) != 0x80) goto bad;
        cp = cp * 64 + (*r->p++ & 63);
      }
      if ((count == 2 && cp < 2048) || (count == 3 && cp < 65536) ||
          (cp >= 0xd800 && cp <= 0xdfff) || cp > 0x10ffff) break;
      encode(&b, cp);
    }
  }
bad:
  free(b.data);
  return NULL;
}

static int digit(unsigned c) { return c >= '0' && c <= '9'; }

static int digits(parser *r) {
  const unsigned char *start = r->p;
  while (r->p < r->end && digit(*r->p)) r->p++;
  return start != r->p;
}

static json_value *parse_number(parser *r) {
  const unsigned char *start = r->p;
  take(r, '-');
  if (!take(r, '0') && !digits(r)) return NULL;
  if (take(r, '.') && !digits(r)) return NULL;
  if (take(r, 'e') || take(r, 'E')) {
    if (!take(r, '+')) take(r, '-');
    if (!digits(r)) return NULL;
  }
  char *s = copy((const char *)start, r->p - start);
  if (!s) return NULL;
  double n = strtod(s, NULL);
  free(s);
  return json_new_number(n);
}

static json_value *parse_value(parser *r, int depth) {
  space(r);
  if (r->p == r->end) return NULL;
  if (*r->p == '"') return parse_string(r);
  if (*r->p == '-' || digit(*r->p)) return parse_number(r);
  if (take(r, 'n')) return take(r,'u') && take(r,'l') && take(r,'l') ? json_new_null() : NULL;
  if (take(r, 't')) return take(r,'r') && take(r,'u') && take(r,'e') ? json_new_bool(1) : NULL;
  if (take(r, 'f'))
    return take(r,'a') && take(r,'l') && take(r,'s') && take(r,'e') ? json_new_bool(0) : NULL;
  if (depth >= JSON_MAX_DEPTH) return NULL;
  int object = take(r, '{');
  if (!object && !take(r, '[')) return NULL;
  char close = object ? '}' : ']';
  json_value *v = object ? json_new_object() : json_new_array();
  space(r);
  if (!v || take(r, close)) return v;
  do {
    space(r);
    json_value *key = object ? parse_string(r) : NULL;
    if (object) {
      space(r);
      if (!key || !take(r, ':')) { json_free(key); break; }
    }
    int rc = insert(v, key ? key->str : NULL, key ? key->len : 0, parse_value(r, depth + 1));
    json_free(key);
    if (rc) break;
    space(r);
    if (take(r, close)) return v;
  } while (take(r, ','));
  json_free(v);
  return NULL;
}

json_value *json_parse(const char *text, size_t len, const char **err) {
  const unsigned char *p = (const unsigned char *)text;
  parser r = {p, p + len};
  json_value *v = parse_value(&r, 0);
  space(&r);
  if (r.p != r.end) { json_free(v); v = NULL; }
  if (err) *err = v ? NULL : "Invalid JSON";
  return v;
}

static void emit(buffer *b, const char *s) {
  while (*s) put(b, *s++);
}

static void quoted(buffer *b, const char *s, size_t n) {
  put(b, '"');
  for (size_t i = 0; i < n; i++) {
    unsigned char c = s[i];
    const char *special = "\"\\/\b\f\n\r\t";
    const char *match = c ? strchr(special, c) : NULL;
    if (match) {
      put(b, '\\');
      put(b, "\"\\/bfnrt"[match - special]);
    } else if (c < 32) {
      const char *hex = "0123456789ABCDEF";
      emit(b, "\\u00");
      put(b, hex[c >> 4]);
      put(b, hex[c & 15]);
    } else put(b, c);
  }
  put(b, '"');
}

static void indent(buffer *b, int depth) {
  put(b, '\n');
  for (int i = 0; i < depth; i++) emit(b, "  ");
}

// Foundation orders decimal VCP keys numerically (16, 18, 153).
static int compare(const void *left, const void *right) {
  const entry *a = left, *b = right;
  size_t i = 0, j = 0;
  while (i < a->len && j < b->len) {
    if (digit(a->key[i]) && digit(b->key[j])) {
      size_t x = i, y = j;
      while (i < a->len && digit(a->key[i])) i++;
      while (j < b->len && digit(b->key[j])) j++;
      if (i - x != j - y) return i - x < j - y ? -1 : 1;
      int cmp = memcmp(a->key + x, b->key + y, i - x);
      if (cmp) return cmp;
    } else {
      int cmp = (unsigned char)a->key[i++] - (unsigned char)b->key[j++];
      if (cmp) return cmp;
    }
  }
  return (i < a->len) - (j < b->len);
}

static void write_value(buffer *b, const json_value *v, int pretty, int depth) {
  switch (v->type) {
    case JSON_NULL: emit(b, "null"); return;
    case JSON_BOOL: emit(b, v->number ? "true" : "false"); return;
    case JSON_NUMBER: {
      char num[64];
      double x = v->number;
      int integer = fabs(x) < 0x1p53 && (int64_t)x == x;
      snprintf(num, sizeof num, integer ? "%.0f" : "%.17g", x);
      emit(b, num);
      return;
    }
    case JSON_STRING: quoted(b, v->str, v->len); return;
    default: break;
  }
  int object = v->type == JSON_OBJECT;
  entry *items = v->items;
  if (pretty && object && v->len > 1) {
    items = malloc(v->len * sizeof(entry));
    if (!items) { b->failed = 1; return; }
    memcpy(items, v->items, v->len * sizeof(entry));
    qsort(items, v->len, sizeof(entry), compare);
  }
  put(b, object ? '{' : '[');
  if (pretty && !v->len) put(b, '\n');
  for (size_t i = 0; i < v->len; i++) {
    if (i) put(b, ',');
    if (pretty) indent(b, depth + 1);
    if (object) {
      quoted(b, items[i].key, items[i].len);
      emit(b, pretty ? " : " : ":");
    }
    write_value(b, items[i].value, pretty, depth + 1);
  }
  if (pretty) indent(b, depth);
  put(b, object ? '}' : ']');
  if (items != v->items) free(items);
}

char *json_write(const json_value *v, int pretty, size_t *len) {
  if (!v) return NULL;
  buffer b = {0};
  write_value(&b, v, pretty, 0);
  put(&b, 0);
  if (b.failed) { free(b.data); return NULL; }
  if (len) *len = b.len - 1;
  return b.data;
}
