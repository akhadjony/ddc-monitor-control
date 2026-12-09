# DDC/CI notes

Protocol details and monitor quirks behind the helper (`native/`). This is useful when adding support for another monitor or debugging one.

## Reaching the monitor on Apple Silicon

- Each external display port appears in the IOKit registry as a `DCPAVServiceProxy` whose `Location` is `External`. `IOAVServiceCreateWithService()` turns it into an `IOAVService`.
- I²C goes through `IOAVServiceWriteI2C()` / `IOAVServiceReadI2C()` with chip address **0x37** and data address **0x51**. These are private APIs, so a macOS update could change them.
- Pairing a port with a monitor name: when walking the IOService plane, the framebuffer entry (`IOMobileFramebufferShim` / `AppleCLCD2`) carrying `DisplayAttributes.ProductAttributes` (name, vendor, product, serial, year) is always visited before the `DCPAVServiceProxy` of the same port.
- A display's key is `VENDOR-PRODUCT-SERIAL`, or `VENDOR-PRODUCT-portN` when the monitor reports serial 0.

See `native/src/iokit_displays.c`.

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

**Timing** (see `DDC_DEFAULT_TIMING` in `native/src/ddc.c`): each request is written twice, 10 ms apart, then the reply is read after 50 ms. After a Set the helper waits 50 ms. A busy or garbled reply (bad checksum or length) is retried up to 4 times, 20 ms apart.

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
