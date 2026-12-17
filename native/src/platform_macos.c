#include "display.h"

#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/IOKitLib.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

/* Private IOKit symbols (Apple Silicon). Stable since macOS 11; used by m1ddc and MonitorControl. */
typedef CFTypeRef IOAVServiceRef;
extern IOAVServiceRef IOAVServiceCreateWithService(CFAllocatorRef allocator, io_service_t service);
extern IOReturn IOAVServiceReadI2C(IOAVServiceRef service, uint32_t chipAddress, uint32_t offset,
                                   void *outputBuffer, uint32_t outputBufferSize);
extern IOReturn IOAVServiceWriteI2C(IOAVServiceRef service, uint32_t chipAddress,
                                    uint32_t dataAddress, void *inputBuffer,
                                    uint32_t inputBufferSize);

static void copy_cfstring(CFTypeRef v, char *out, size_t cap) {
  out[0] = '\0';
  if (v && CFGetTypeID(v) == CFStringGetTypeID())
    CFStringGetCString((CFStringRef)v, out, (CFIndex)cap, kCFStringEncodingUTF8);
}

static long cfnumber(CFTypeRef v) {
  long n = 0;
  if (v && CFGetTypeID(v) == CFNumberGetTypeID()) CFNumberGetValue((CFNumberRef)v, kCFNumberLongType, &n);
  return n;
}

/* Reads DisplayAttributes.ProductAttributes from a framebuffer entry. Returns 1 if present. */
static int read_display_attributes(io_registry_entry_t e, ddc_display_info *d) {
  CFTypeRef attrs = IORegistryEntryCreateCFProperty(e, CFSTR("DisplayAttributes"), kCFAllocatorDefault, 0);
  if (!attrs) return 0;
  int found = 0;
  if (CFGetTypeID(attrs) == CFDictionaryGetTypeID()) {
    CFTypeRef product = CFDictionaryGetValue((CFDictionaryRef)attrs, CFSTR("ProductAttributes"));
    if (product && CFGetTypeID(product) == CFDictionaryGetTypeID()) {
      CFDictionaryRef p = (CFDictionaryRef)product;
      copy_cfstring(CFDictionaryGetValue(p, CFSTR("ProductName")), d->name, sizeof d->name);
      copy_cfstring(CFDictionaryGetValue(p, CFSTR("ManufacturerID")), d->vendor, sizeof d->vendor);
      copy_cfstring(CFDictionaryGetValue(p, CFSTR("AlphanumericSerialNumber")), d->serial_text,
                    sizeof d->serial_text);
      d->product_id = (unsigned)cfnumber(CFDictionaryGetValue(p, CFSTR("ProductID")));
      d->serial = (unsigned)cfnumber(CFDictionaryGetValue(p, CFSTR("SerialNumber")));
      d->year = (int)cfnumber(CFDictionaryGetValue(p, CFSTR("YearOfManufacture")));
      found = 1;
    }
  }
  CFRelease(attrs);
  return found;
}

static int is_external(io_registry_entry_t e) {
  CFTypeRef loc = IORegistryEntryCreateCFProperty(e, CFSTR("Location"), kCFAllocatorDefault, 0);
  int ext = 0;
  if (loc) {
    ext = CFGetTypeID(loc) == CFStringGetTypeID() &&
          CFStringCompare((CFStringRef)loc, CFSTR("External"), 0) == kCFCompareEqualTo;
    CFRelease(loc);
  }
  return ext;
}

static int av_write(void *ctx, const uint8_t *pkt, size_t n) {
  return IOAVServiceWriteI2C((IOAVServiceRef)ctx, DDC_I2C_ADDR, DDC_HOST_ADDR, (void *)pkt,
                             (uint32_t)n) == kIOReturnSuccess ? 0 : -1;
}

static int av_read(void *ctx, uint8_t *buf, size_t n) {
  return IOAVServiceReadI2C((IOAVServiceRef)ctx, DDC_I2C_ADDR, DDC_HOST_ADDR, buf, (uint32_t)n) ==
                 kIOReturnSuccess ? 0 : -1;
}

static void av_sleep(void *ctx, unsigned us) {
  (void)ctx;
  usleep(us);
}

static void av_release(ddc_display *d) { CFRelease(d->impl); }

const char *ddc_platform_name(void) { return "macos"; }

int ddc_platform_enumerate(ddc_display *out, int max) {
  static ddc_display_ops ops;
  ops = DDC_RAW_DISPLAY_OPS;
  ops.release = av_release;
  if (!out || max <= 0) return 0;
  io_registry_entry_t root = IORegistryGetRootEntry(kIOMainPortDefault);
  io_iterator_t it = 0;
  if (IORegistryEntryCreateIterator(root, kIOServicePlane, kIORegistryIterateRecursively, &it) !=
      KERN_SUCCESS) {
    IOObjectRelease(root);
    return 0;
  }

  /* In the service plane a framebuffer (carrying the display's identity) is always
   * visited before the DCPAVServiceProxy that drives the same port. */
  ddc_display_info pending;
  int have_pending = 0;
  int count = 0;
  io_registry_entry_t e;
  while ((e = IOIteratorNext(it)) != 0) {
    io_name_t name;
    if (IORegistryEntryGetName(e, name) == KERN_SUCCESS) {
      if (!strcmp(name, "AppleCLCD2") || !strcmp(name, "IOMobileFramebufferShim")) {
        memset(&pending, 0, sizeof pending);
        have_pending = read_display_attributes(e, &pending);
      } else if (!strcmp(name, "DCPAVServiceProxy") && count < max && is_external(e)) {
        IOAVServiceRef av = IOAVServiceCreateWithService(kCFAllocatorDefault, e);
        if (av) {
          out[count] = (ddc_display){
            .ops = &ops, .timing = DDC_DEFAULT_TIMING, .impl = (void *)av,
            .transport = {av_write, av_read, av_sleep, (void *)av},
          };
          ddc_display_info *d = &out[count].info;
          if (have_pending) {
            *d = pending;
          } else {
            memset(d, 0, sizeof *d);
            snprintf(d->name, sizeof d->name, "External display %d", count + 1);
          }
          if (!d->name[0]) snprintf(d->name, sizeof d->name, "External display %d", count + 1);
          ddc_display_make_key(d, count);
          count++;
          have_pending = 0;
        }
      }
    }
    IOObjectRelease(e);
  }
  IOObjectRelease(it);
  IOObjectRelease(root);
  return count;
}
