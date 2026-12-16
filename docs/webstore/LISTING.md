# Chrome Web Store listing: copy and paste

Everything the Developer Dashboard asks for, ready to paste. The steps around it are in [PUBLISHING.md](PUBLISHING.md).

---

## Store listing tab

**Item name** (from the manifest)

```
DDC Monitor Control
```

**Summary** (from the manifest `description`, 86 of 132 characters)

```
Change your external monitor's brightness, colour, picture modes and more over DDC/CI.
```

**Description** (plain text; the store doesn't render Markdown)

```
Control your external monitor's own settings from Chrome: brightness, contrast, colour preset, display mode, input, volume and more, without reaching for the buttons on the monitor.

BEFORE YOU INSTALL
• Works on Apple Silicon Macs (M1, M2, M3, M4 and later) with macOS 12 or later, on Linux, and on Windows 10 and 11. It does not work on Intel Macs or ChromeOS.
• Needs a small, free, open-source helper app on your computer, because browsers can't talk to monitor hardware by themselves. The extension shows you how to install it.
• Your monitor must support DDC/CI (most monitors from the last ten years do). Built-in laptop screens, Apple Studio Display / Pro Display XDR and most TVs can't be controlled. Many docks and all DisplayLink adapters block DDC/CI.

PICTURE MODES, DAY AND NIGHT
• Coding, Gaming, Movie, Reading and Photo & Design, each with a Day and a Night version.
• Turn on Auto day/night and the monitor switches between them at the times you choose.
• Save your own picture as a custom mode, and undo the last mode change with one click.
• Modes adapt to your monitor: they use the closest colour presets and display modes it offers.

ALL OF YOUR MONITOR'S SETTINGS
• The controls are built from the list of settings your monitor reports, so you see exactly what it supports.
• Brightness, contrast and sharpness sliders, colour presets, display modes, RGB gains, volume, input source, menu language, power and resets.
• Every change is read back from the monitor to confirm it took effect.
• Changes that could blank your screen (input, power, resets) ask before they happen.
• Live readings: refresh rate, firmware version and more.

PRIVATE BY DESIGN
• No account, no tracking, no ads, no network requests. Your settings stay on your computer.

GETTING STARTED
1. Add this extension to Chrome.
2. Install the helper app: https://github.com/akhadjony/ddc-monitor-control#installation
3. Click the Monitor Control icon. Your monitor appears with a green "DDC/CI connected" dot.

Open source under the MIT license: https://github.com/akhadjony/ddc-monitor-control
```

**Category:** Tools (in the Productivity group). If the dashboard's list differs, pick the closest match.

**Language:** English

**Graphic assets** (in this folder):

| Field | File |
|---|---|
| Store icon (128×128) | `extension/icons/icon128.png` |
| Screenshot 1 (1280×800) | `docs/webstore/screenshot-1-modes.jpg` |
| Screenshot 2 (1280×800) | `docs/webstore/screenshot-2-picture.jpg` |
| Screenshot 3 (1280×800) | `docs/webstore/screenshot-3-system.jpg` |
| Small promo tile (440×280, optional) | `docs/webstore/promo-small-440x280.jpg` |

Regenerate them with `make store-assets` after changing the UI.

**Official URL:** none (leave empty unless you own a verified domain).
**Homepage URL:** `https://github.com/akhadjony/ddc-monitor-control`
**Support URL:** `https://github.com/akhadjony/ddc-monitor-control/issues`

---

## Privacy tab

**Single purpose description**

```
Lets the user view and change their external monitor's hardware settings (brightness, contrast, colour preset, display mode, input and similar) from Chrome, through a companion helper app on the computer, including ready-made day and night picture modes.
```

**Permission justifications**

`nativeMessaging`

```
A monitor's settings can only be read and changed over the display cable (DDC/CI), which a browser cannot reach. The extension sends requests such as "set brightness to 60" to its own companion helper app (com.ddc_monitor_control.host) through native messaging and reads back the monitor's values. It talks to no other native application.
```

`storage`

```
Stores the user's own choices on their computer: day/night switch times, saved custom picture modes, the last applied mode, one step of undo history, and the cached list of settings the monitor supports. Nothing is synced or sent anywhere.
```

`alarms`

```
Checks once a minute whether one of the user's day/night switch times has passed, so the monitor can be switched between the Day and Night versions of the current picture mode while the popup is closed. Only used when the user turns on Auto day/night.
```

**Are you using remote code?** No, I am not using remote code.

**Data usage:** tick **none** of the data categories. The extension stores data only on the device and transmits nothing.

Tick all three certifications:

- I do not sell or transfer user data to third parties, outside of the approved use cases.
- I do not use or transfer user data for purposes that are unrelated to my item's single purpose.
- I do not use or transfer user data to determine creditworthiness or for lending purposes.

**Privacy policy URL**

```
https://github.com/akhadjony/ddc-monitor-control/blob/main/PRIVACY.md
```

---

## Distribution tab

- **Payments:** Free
- **Visibility:** Public (or Unlisted, if you only want people with the link to find it)
- **Regions:** All regions

---

## Test instructions (for the reviewer)

```
This extension controls external monitors over DDC/CI and needs its open-source helper app, which runs on Apple Silicon Macs, Linux and Windows 10/11.

Without the helper (any computer): the popup shows "Helper app not installed" with a link to the install guide and a Try again button. That is the expected behaviour.

With the helper (a supported computer + external monitor with DDC/CI):
1. Install the helper: https://github.com/akhadjony/ddc-monitor-control#installation
   Mac: clone the repository and run ./scripts/install.sh (needs Apple's command line tools: xcode-select --install).
   Windows: download the repository as a ZIP, extract it and double-click scripts\install-windows.cmd.
   Linux: clone the repository and run ./scripts/install.sh (needs gcc and make).
2. Open the popup: the monitor's name appears with "DDC/CI connected".
3. Modes tab: click Day or Night under a mode; the monitor's picture changes. "Undo last mode change" restores it.
4. Picture tab: move the Brightness slider; the monitor follows.

No account or login is needed. The extension makes no network requests.
```
