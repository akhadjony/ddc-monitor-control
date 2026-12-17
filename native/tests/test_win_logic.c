#include <string.h>

#include "check.h"
#include "win_logic.h"

TEST(errors) {
  CHECK_EQ(winl_map_error(WINL_ERROR_GRAPHICS_DDCCI_VCP_NOT_SUPPORTED), DDC_ERR_UNSUPPORTED);
  CHECK_EQ(winl_map_error(WINL_ERROR_GRAPHICS_DDCCI_INVALID_MESSAGE_CHECKSUM), DDC_ERR_CHECKSUM);
  CHECK_EQ(winl_map_error(WINL_ERROR_GRAPHICS_DDCCI_INVALID_DATA), DDC_ERR_FORMAT);
  CHECK_EQ(winl_map_error(WINL_ERROR_GRAPHICS_DDCCI_MONITOR_RETURNED_INVALID_TIMING_STATUS_BYTE), DDC_ERR_FORMAT);
  CHECK_EQ(winl_map_error(WINL_ERROR_GRAPHICS_DDCCI_INVALID_MESSAGE_COMMAND), DDC_ERR_FORMAT);
  CHECK_EQ(winl_map_error(WINL_ERROR_GRAPHICS_DDCCI_INVALID_MESSAGE_LENGTH), DDC_ERR_FORMAT);
  CHECK_EQ(winl_map_error(WINL_ERROR_GRAPHICS_I2C_NOT_SUPPORTED), DDC_ERR_IO);
  CHECK_EQ(winl_map_error(WINL_ERROR_GRAPHICS_I2C_DEVICE_DOES_NOT_EXIST), DDC_ERR_IO);
  CHECK_EQ(winl_map_error(WINL_ERROR_GRAPHICS_I2C_ERROR_TRANSMITTING_DATA), DDC_ERR_IO);
  CHECK_EQ(winl_map_error(WINL_ERROR_GRAPHICS_I2C_ERROR_RECEIVING_DATA), DDC_ERR_IO);
  CHECK_EQ(winl_map_error(WINL_ERROR_GRAPHICS_INVALID_PHYSICAL_MONITOR_HANDLE), DDC_ERR_NO_DISPLAY);
  CHECK_EQ(winl_map_error(WINL_ERROR_GRAPHICS_MONITOR_NO_LONGER_EXISTS), DDC_ERR_NO_DISPLAY);
  CHECK_EQ(winl_map_error(WINL_ERROR_GEN_FAILURE), DDC_ERR_IO);
  CHECK_EQ(winl_map_error(123), DDC_ERR_IO);
  CHECK(winl_should_retry(DDC_ERR_IO));
  CHECK(winl_should_retry(DDC_ERR_CHECKSUM));
  CHECK(winl_should_retry(DDC_ERR_FORMAT));
  CHECK(winl_should_retry(DDC_ERR_BUSY));
  CHECK(!winl_should_retry(DDC_OK));
  CHECK(!winl_should_retry(DDC_ERR_UNSUPPORTED));
  CHECK(!winl_should_retry(DDC_ERR_NO_DISPLAY));
  CHECK(!winl_should_retry(DDC_ERR_ARG));
}

TEST(identity) {
  CHECK(winl_is_internal_output(0x80000000UL));
  CHECK(winl_is_internal_output(6));
  CHECK(winl_is_internal_output(11));
  CHECK(winl_is_internal_output(13));
  CHECK(!winl_is_internal_output(5));
  CHECK(!winl_is_internal_output(10));
  CHECK(!winl_is_internal_output(4));
  CHECK(winl_path_equal("\\\\?\\DISPLAY#DELA241#abc", "\\\\?\\display#dela241#ABC"));
  CHECK(!winl_path_equal("ABC", "abcd"));
  CHECK(!winl_path_equal("abc", "abd"));
}

TEST(replies) {
  CHECK_EQ(winl_vcp_type(0), 1);
  CHECK_EQ(winl_vcp_type(1), 0);
  char buf[32];
  CHECK_EQ(winl_clean_caps("(prot(monitor))\0", 16, buf, sizeof buf), 15);
  CHECK_STR(buf, "(prot(monitor))");
  CHECK_EQ(winl_clean_caps("abc \t\r\n", 7, buf, sizeof buf), 3);
  CHECK_STR(buf, "abc");
  CHECK_EQ(winl_clean_caps("abc", 3, buf, 3), 2);
  CHECK_STR(buf, "ab");
  CHECK_EQ(winl_clean_caps("abc", 3, NULL, 0), 0);
}

int main(void) {
  RUN(errors);
  RUN(identity);
  RUN(replies);
  return CHECK_SUMMARY();
}
