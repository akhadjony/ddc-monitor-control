#include <string.h>

#include "check.h"
#include "edid.h"
#include "fixtures/edid_u3425we_sanitized.h"

TEST(parses_dell_identity) {
  edid_info e;
  CHECK_EQ(edid_parse(EDID_U3425WE, sizeof EDID_U3425WE, &e), 0);
  CHECK_STR(e.vendor, "DEL");
  CHECK_EQ(e.product_id, 41537); /* 0xA241 */
  CHECK_EQ(e.serial, 1);
  CHECK_EQ(e.year, 2024);
  CHECK_STR(e.name, "DELL U3425WE");
  CHECK_STR(e.serial_text, "MOCK001");
}

TEST(rejects_bad_input) {
  edid_info e;
  unsigned char b[128];
  memcpy(b, EDID_U3425WE, 128);
  CHECK_EQ(edid_parse(b, 127, &e), -1);
  b[127] ^= 1;
  CHECK_EQ(edid_parse(b, 128, &e), -1); /* checksum */
  memcpy(b, EDID_U3425WE, 128);
  b[0] = 0x01;
  CHECK_EQ(edid_parse(b, 128, &e), -1); /* header */
  CHECK(!edid_has_header(b, 128));
  CHECK(edid_has_header(EDID_U3425WE, 8));
  CHECK(!edid_has_header(EDID_U3425WE, 7));
}

TEST(missing_descriptors_give_empty_strings) {
  unsigned char b[128];
  memcpy(b, EDID_U3425WE, 128);
  for (int i = 54; i < 126; i++) b[i] = 0x01; /* no 0xFC / 0xFF descriptors */
  int sum = 0;
  for (int i = 0; i < 127; i++) sum += b[i];
  b[127] = (unsigned char)((256 - sum % 256) % 256);
  edid_info e;
  CHECK_EQ(edid_parse(b, 128, &e), 0);
  CHECK_STR(e.name, "");
  CHECK_STR(e.serial_text, "");
  CHECK_STR(e.vendor, "DEL");
}

TEST(model_year_and_unset_year) {
  unsigned char b[128];
  memcpy(b, EDID_U3425WE, 128);
  b[16] = 0xFF; b[17] = 0x20; /* model year 2022 */
  int sum = 0;
  for (int i = 0; i < 127; i++) sum += b[i];
  b[127] = (unsigned char)((256 - sum % 256) % 256);
  edid_info e;
  CHECK_EQ(edid_parse(b, 128, &e), 0);
  CHECK_EQ(e.year, 2022);
}

int main(void) {
  RUN(parses_dell_identity);
  RUN(rejects_bad_input);
  RUN(missing_descriptors_give_empty_strings);
  RUN(model_year_and_unset_year);
  return CHECK_SUMMARY();
}
