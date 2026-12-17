/* Windows-specific decisions as pure functions, so they are tested on every OS. */
#ifndef WIN_LOGIC_H
#define WIN_LOGIC_H

#include <stdint.h>
#include "ddc_proto.h"

/* Win32 error codes from winerror.h (values fixed by the Windows SDK). */
#define WINL_ERROR_GEN_FAILURE 31UL
#define WINL_ERROR_GRAPHICS_I2C_NOT_SUPPORTED 0xC0262580UL
#define WINL_ERROR_GRAPHICS_I2C_DEVICE_DOES_NOT_EXIST 0xC0262581UL
#define WINL_ERROR_GRAPHICS_I2C_ERROR_TRANSMITTING_DATA 0xC0262582UL
#define WINL_ERROR_GRAPHICS_I2C_ERROR_RECEIVING_DATA 0xC0262583UL
#define WINL_ERROR_GRAPHICS_DDCCI_VCP_NOT_SUPPORTED 0xC0262584UL
#define WINL_ERROR_GRAPHICS_DDCCI_INVALID_DATA 0xC0262585UL
#define WINL_ERROR_GRAPHICS_DDCCI_MONITOR_RETURNED_INVALID_TIMING_STATUS_BYTE 0xC0262586UL
#define WINL_ERROR_GRAPHICS_DDCCI_INVALID_MESSAGE_COMMAND 0xC0262589UL
#define WINL_ERROR_GRAPHICS_DDCCI_INVALID_MESSAGE_LENGTH 0xC026258AUL
#define WINL_ERROR_GRAPHICS_DDCCI_INVALID_MESSAGE_CHECKSUM 0xC026258BUL
#define WINL_ERROR_GRAPHICS_INVALID_PHYSICAL_MONITOR_HANDLE 0xC026258CUL
#define WINL_ERROR_GRAPHICS_MONITOR_NO_LONGER_EXISTS 0xC026258DUL

/* Maps GetLastError() after a failed Dxva2 call to a ddc_status. */
ddc_status winl_map_error(unsigned long err);
/* 1 if a failed call with this status is worth retrying (IO, CHECKSUM, BAD_REPLY, BUSY). */
int winl_should_retry(ddc_status s);
/* MC_VCP_CODE_TYPE (MC_MOMENTARY = 0, MC_SET_PARAMETER = 1) -> DDC type byte (0 = set parameter, 1 = momentary). */
uint8_t winl_vcp_type(int mc_type);
/* 1 for DISPLAYCONFIG_VIDEO_OUTPUT_TECHNOLOGY values of built-in panels:
 * INTERNAL (0x80000000), LVDS (6), DISPLAYPORT_EMBEDDED (11), UDI_EMBEDDED (13). */
int winl_is_internal_output(unsigned long output_technology);
/* ASCII case-insensitive equality of device paths (UTF-8 strings). */
int winl_path_equal(const char *a, const char *b);
/* Copies a capabilities reply into buf without a trailing NUL or trailing whitespace. */
size_t winl_clean_caps(const char *reply, size_t reply_len, char *buf, size_t cap);

#endif
