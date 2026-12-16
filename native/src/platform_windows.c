/* platform_windows.c — replaced by the real backend in Task B2.2. */
#include "display.h"
const char *ddc_platform_name(void) { return "windows"; }
int ddc_platform_enumerate(ddc_display *out, int max) { (void)out; (void)max; return 0; }
