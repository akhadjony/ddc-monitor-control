/*
 * Minimal JSON (RFC 8259) for the native-messaging host: parse, build, write.
 * Strings are UTF-8 and may contain NUL (lengths are tracked). Numbers are doubles.
 */
#ifndef JSON_H
#define JSON_H

#include <stddef.h>

typedef enum { JSON_NULL, JSON_BOOL, JSON_NUMBER, JSON_STRING, JSON_ARRAY, JSON_OBJECT } json_type;
typedef struct json_value json_value;

#define JSON_MAX_DEPTH 32

/* Parses exactly one value (surrounding whitespace allowed). Returns NULL on error and,
 * if err is not NULL, sets *err to a static message. Rejects invalid UTF-8, lone
 * surrogates, control characters in strings, trailing data and nesting deeper than
 * JSON_MAX_DEPTH. Duplicate object keys: the last one wins. */
json_value *json_parse(const char *text, size_t len, const char **err);
void json_free(json_value *v);
json_value *json_clone(const json_value *v);

json_type json_typeof(const json_value *v);          /* JSON_NULL for a NULL pointer */
int json_bool(const json_value *v);                  /* 0 unless JSON_BOOL true */
double json_number(const json_value *v);             /* 0 unless JSON_NUMBER */
/* 1 and *out set if v is a number with no fractional part in [min, max]; else 0. */
int json_integer(const json_value *v, long min, long max, long *out);
const char *json_string(const json_value *v, size_t *len); /* NULL unless JSON_STRING */
size_t json_array_size(const json_value *v);
json_value *json_array_get(const json_value *v, size_t i);
size_t json_object_size(const json_value *v);
const char *json_object_key(const json_value *v, size_t i);
json_value *json_object_value(const json_value *v, size_t i);
json_value *json_object_get(const json_value *v, const char *key); /* NULL if absent */

json_value *json_new_null(void);
json_value *json_new_bool(int b);
json_value *json_new_number(double n);
json_value *json_new_string(const char *utf8);                 /* NUL-terminated */
json_value *json_new_string_len(const char *utf8, size_t len);
json_value *json_new_string_latin1(const char *bytes, size_t len); /* each byte -> U+0000..U+00FF */
json_value *json_new_array(void);
json_value *json_new_object(void);
/* Both take ownership of the value (freed on failure). Return 0 on success. */
int json_array_append(json_value *arr, json_value *item);
int json_object_set(json_value *obj, const char *key, json_value *val); /* replaces in place */

/* Returns a malloc'd NUL-terminated string (caller frees); *len excludes the NUL.
 * Compact: no whitespace, keys in insertion order.
 * Pretty: byte-identical to NSJSONSerialization with PrettyPrinted|SortedKeys, which
 *   the golden CLI files pin down: 2-space indent, `"key" : value`, keys sorted bytewise.
 * Integral numbers with |n| < 2^53 print without a decimal point; others use %.17g.
 * Escapes: \" \\ \b \f \n \r \t, other C0 controls as \u00XX; '/' is written as the golden files show. */
char *json_write(const json_value *v, int pretty, size_t *len);

#endif
