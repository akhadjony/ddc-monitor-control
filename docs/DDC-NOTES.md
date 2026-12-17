# DDC/CI notes

Protocol details and monitor quirks behind the helper (`native/`). This is useful when adding support for another monitor or debugging one.

## Reaching the monitor on Apple Silicon

- Each external display port appears in the IOKit registry as a `DCPAVServiceProxy` whose `Location` is `External`. `IOAVServiceCreateWithService()` turns it into an `IOAVService`.
- I²C goes through `IOAVServiceWriteI2C()` / `IOAVServiceReadI2C()` with chip address **0x37** and data address **0x51**. These are private APIs, so a macOS update could change them.
- Pairing a port with a monitor name: when walking the IOService plane, the framebuffer entry (`IOMobileFramebufferShim` / `AppleCLCD2`) carrying `DisplayAttributes.ProductAttributes` (name, vendor, product, serial, year) is always visited before the `DCPAVServiceProxy` of the same port.
- A display's key is `VENDOR-PRODUCT-SERIAL`, or `VENDOR-PRODUCT-portN` when the monitor reports serial 0. Linux and Windows use the same format, with the three numbers taken from the monitor's EDID (manufacturer ID, product code and serial number).

See `native/src/platform_macos.c`.

## Reaching the monitor on Linux

- **Finding monitors.** Each connector is a `/sys/class/drm/card<N>-<connector>` entry. The helper takes the ones whose `status` reads `connected`, skips built-in panels (`eDP-*`, `LVDS-*`, `DSI-*`), and reads the monitor's EDID from the connector's `edid` file.
- **Finding the connector's I²C bus,** in this order:
  1. the `ddc` symlink, which points at `i2c-N` (HDMI, DVI and VGA on i915, amdgpu and nouveau);
  2. an `i2c-N` child (DisplayPort AUX);
  3. an `i2c-N` inside a `drm_dp_aux<k>` child.
- **EDID matching.** When sysfs names no bus, the helper reads the EDID at address 0x50 on each candidate bus and takes the first one whose 128-byte base block equals the connector's EDID. A bus that sysfs gives to another connector is never a candidate. If sysfs has no DRM connectors at all (the NVIDIA proprietary driver without kernel modesetting), every candidate bus that returns a valid EDID becomes a monitor, named from that EDID.
- **Ignored adapters.** Candidates come from `/sys/bus/i2c/devices/i2c-N`. An adapter whose `name` starts with one of these (ignoring case) is never a display bus, so it is never opened: `SMBus`, `Synopsys DesignWare`, `i2c-designware`, `AMDGPU SMU`, `nvkm-`, `Intel GPIO`, `CCGx`, `ELAN`, `HID`. Neither is an adapter whose name can't be read.
- **Safety.** On `/dev/i2c-N` the helper selects 0x50 with `I2C_SLAVE` (never `I2C_SLAVE_FORCE`), writes the single offset byte `0x00` and reads 128 bytes. Only when the header (`00 FF FF FF FF FF FF 00`) and checksum are valid, and the EDID still matches the connector's (a hotplug can swap monitors), does it select 0x37 on that same open handle. It writes nothing else to 0x50 and selects no other address. `native/tests/test_linux.c` checks these rules against a fake bus.
- **The 0x51 prefix.** On macOS, `IOAVServiceWriteI2C()` takes 0x51 as a separate data address. `/dev/i2c-N` has no such argument, so the helper puts `0x51` in front of every packet it writes to 0x37. Packets, replies and timing are otherwise the same as on macOS.
- **Issue codes.** A display that can't be reached because of the setup gets an `issue` in `detect`, `ddc` is `false`, and the helper sends it nothing:

  | Code | Cause |
  |---|---|
  | `I2C_DEV_MISSING` | Opening `/dev/i2c-N` fails with `ENOENT`, `ENODEV` or `ENXIO`: the `i2c-dev` driver isn't loaded. |
  | `I2C_PERMISSION` | Opening it fails with `EACCES` or `EPERM`. |
  | `I2C_BUSY` | `I2C_SLAVE` fails with `EBUSY` at 0x50 or 0x37: a kernel driver has claimed the address. |
  | `NO_I2C_BUS` | No bus matched the monitor, the bus returned no valid EDID or a different one, or selecting 0x37 failed. When matching failed because candidate buses couldn't be opened, the code is `I2C_PERMISSION` or `I2C_DEV_MISSING` instead. |

- **Access.** `./scripts/install.sh --setup-i2c` writes `i2c-dev` to `/etc/modules-load.d/ddc-monitor-control.conf`, and a udev rule to `/etc/udev/rules.d/60-ddc-monitor-control.rules` that tags `i2c-dev` devices on PCI display controllers (class `0x030000` or `0x038000`) with `uaccess`, so the logged-in user can open them without joining a group.

See `native/src/linux_discovery.c`, `native/src/linux_i2c.c` and `native/src/platform_linux.c`.

## Reaching the monitor on Windows

- **Dxva2.** `EnumDisplayMonitors` lists the desktop's monitors, and `GetPhysicalMonitorsFromHMONITOR` gives a handle for each physical monitor behind one. Reads and writes go through `GetVCPFeatureAndVCPFeatureReply` and `SetVCPFeature`, and the capabilities string through `GetCapabilitiesStringLength` and `CapabilitiesRequestAndCapabilitiesReply`. Windows builds the packets and handles checksums and timing itself, so `native/src/ddc.c` isn't used. The helper strips the capabilities reply's trailing NUL and whitespace.
- **Identity lookup.** Dxva2 doesn't say which monitor a handle belongs to. The helper asks `QueryDisplayConfig` for the active display paths and matches the nth physical monitor of a GDI device (such as `\\.\DISPLAY1`) to the nth active path whose source has that GDI name. The path's target gives the output technology, the monitor's friendly name and its device path. SetupAPI then finds the monitor interface with that device path (compared ignoring case) and reads the `EDID` value from its registry key, which gives vendor, product, serial and year as on Linux. Without a valid EDID the vendor is `UNK`, and the name falls back to the friendly name, then the physical monitor's description, then "External display N". A monitor without a matching path is left out.
- **Built-in panels.** Paths whose output technology is INTERNAL (`0x80000000`), LVDS (6), DISPLAYPORT_EMBEDDED (11) or UDI_EMBEDDED (13) are skipped.
- **No handle.** A monitor for which Windows gives no physical-monitor handle is listed with `issue` `NO_PHYSICAL_MONITOR` and `ddc` `false`.
- **Type inversion.** Dxva2's `MC_VCP_CODE_TYPE` is the opposite of the DDC/CI type byte: `MC_MOMENTARY` is 0 and `MC_SET_PARAMETER` is 1, while in a DDC/CI reply 0 means set parameter and 1 momentary. The helper converts it, so `type` means the same on every platform.
- **Error mapping.** After a failed call, `GetLastError()` becomes one of the helper's error codes:

  | Win32 error | Helper error |
  |---|---|
  | `ERROR_GRAPHICS_DDCCI_VCP_NOT_SUPPORTED` | `UNSUPPORTED` |
  | `ERROR_GRAPHICS_DDCCI_INVALID_MESSAGE_CHECKSUM` | `CHECKSUM` |
  | `ERROR_GRAPHICS_DDCCI_INVALID_DATA`, `ERROR_GRAPHICS_DDCCI_MONITOR_RETURNED_INVALID_TIMING_STATUS_BYTE`, `ERROR_GRAPHICS_DDCCI_INVALID_MESSAGE_COMMAND`, `ERROR_GRAPHICS_DDCCI_INVALID_MESSAGE_LENGTH` | `BAD_REPLY` |
  | `ERROR_GRAPHICS_INVALID_PHYSICAL_MONITOR_HANDLE`, `ERROR_GRAPHICS_MONITOR_NO_LONGER_EXISTS` | `NO_DISPLAY` |
  | anything else, such as `ERROR_GEN_FAILURE` or the I²C transmit and receive errors | `IO` |

  `IO`, `CHECKSUM`, `BAD_REPLY` and `BUSY` failures are tried up to three times in all, 50 ms apart.

See `native/src/platform_windows.c` and `native/src/win_logic.c`.

## Wire format

Requests are written to data address 0x51 as `[0x80 | length] [payload…] [checksum]`, where

```
request checksum = 0x6E ^ 0x51 ^ (every byte before the checksum)
```

| Request | Bytes |
|---|---|
| Get VCP 0x10 (brightness) | `82 01 10 AC` |
| Set VCP 0x10 to 50 | `84 03 10 00 32 9A` |
| Capabilities, offset 0 | `83 F3 00 00 4F` |

Replies start with the display address 0x6E and a length byte:

```
6E 88 02 00 10 00 00 64 00 3C FC
│  │  │  │  │  │  └─┬─┘ └─┬─┘ └ checksum = 0x50 ^ (every byte before it)
│  │  │  │  │  │    │     └ current = 0x003C (60)
│  │  │  │  │  │    └ maximum = 0x0064 (100)
│  │  │  │  │  └ type (0 = set parameter)
│  │  │  │  └ VCP code 0x10
│  │  │  └ result (0 = supported)
│  │  └ opcode 0x02 = Get VCP reply
│  └ 0x80 | 8 payload bytes
└ display address
```

**Capabilities** come back as opcode `0xE3` replies: a 2-byte offset followed by a fragment of the capabilities string. The checksum sits right after the fragment, so it's found by length, not at the end of the read buffer. Keep requesting at increasing offsets until a fragment is empty. The Dell U3425WE sends **26-byte** fragments (437 bytes in total).

**Timing** on macOS and Linux (see `DDC_DEFAULT_TIMING` in `native/src/ddc.c`; on Windows, Dxva2 does its own): each request is written twice, 10 ms apart, then the reply is read after 50 ms. After a Set the helper waits 50 ms. A busy or garbled reply (bad checksum or length) is retried up to 4 times, 20 ms apart.

## Dell U3425WE quirks

Capabilities string, verbatim:

```
(prot(monitor)type(LCD)model(U3425WE)cmds(01 02 03 07 0C E3 F3)vcp(02 04 05 08 10 12 14(01 04 05 06 08 09 0B 0C) 16 18 1A 52 60(19 0F 11 ) 62 66(00F2) 67 68 87 AC AE B2 B6 C6 C8 C9 CA CC(02 0A 03 04 08 09 0D 06 ) D6(01 04 05) DC(00 03 05 ) DF E0 E1 E2(00 02 04 0C 0D 0F 10 11 13 0B 1A 1B 3D 14 ) E4(00 01) E5 E7(02 03) E8 E9(00 01 02 21 22 24 2B 2C ) EA(FC F8 ) F0(09 0A A1 ) EE EF(00 01 0F) F1 F2 FD)mswhql(1)asset_eep(40)mccs_ver(2.1))
```

- **Display mode (0xDC) and colour preset (0x14) are one shared setting.** Setting 0xDC to Movie (3) or Game (5) makes 0x14 read `0x0C`. Writing any 0x14 value sets 0xDC back to Standard (0). Setting 0xDC back to 0 brings back the colour preset that was active before. The mode planner writes 0xDC first for this reason, and Undo restores 0x14 only when 0xDC is Standard.
- **Input source (0x60)** reads as `0x0F0F` for DisplayPort 1; only the low byte is meaningful. Listed inputs: `0x19` USB-C, `0x0F` DisplayPort 1, `0x11` HDMI 1.
- **Horizontal frequency (0xAC)** is `((max & 0xFF) << 16) | current`, in Hz.
- **Refresh rate (0xAE)** is in 0.01 Hz units: `12010` means 120.10 Hz.
- **0xE0–0xFF** are Dell's own undocumented codes. The extension shows them read-only unless Expert mode is on, with hints for the few whose purpose is reasonably known (0xE7, 0xE8, 0xE9, 0xF0).

The simulated monitor (`native/src/mock_monitor.c`, `ddc-host --mock`) reproduces these behaviours, so the tests cover them without hardware.
