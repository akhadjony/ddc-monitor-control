#ifndef PLATFORM_WINDOWS_INTERNAL_H
#define PLATFORM_WINDOWS_INTERNAL_H

#include <windows.h>
#include <lowlevelmonitorconfigurationapi.h>

#include "display.h"

typedef struct {
  DWORD technology;
  WCHAR friendly[64];
  BYTE edid[128];
} win_identity;

typedef struct {
  __typeof__(&EnumDisplayMonitors) enumerate;
  __typeof__(&GetMonitorInfoW) info;
  __typeof__(&GetNumberOfPhysicalMonitorsFromHMONITOR) count;
  __typeof__(&GetPhysicalMonitorsFromHMONITOR) physical;
  __typeof__(&DestroyPhysicalMonitor) destroy;
  __typeof__(&GetVCPFeatureAndVCPFeatureReply) get;
  __typeof__(&SetVCPFeature) set;
  __typeof__(&GetCapabilitiesStringLength) length;
  __typeof__(&CapabilitiesRequestAndCapabilitiesReply) caps;
  __typeof__(&GetLastError) error;
  __typeof__(&Sleep) sleep;
  __typeof__(&WideCharToMultiByte) convert;
  int (*monitor_identity)(const wchar_t *gdi_device, int index, win_identity *out);
} win_api;

int win_enumerate_with(const win_api *api, ddc_display *out, int max);

#endif
