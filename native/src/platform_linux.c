/* platform_linux.c — replaced by the real backend in Task B1.3. */
#include "display.h"
const char *ddc_platform_name(void) { return "linux"; }
int ddc_platform_enumerate(ddc_display *out, int max) { (void)out; (void)max; return 0; }
