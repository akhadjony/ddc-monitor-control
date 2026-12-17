# DDC Monitor Control

[![CI](https://github.com/akhadjony/ddc-monitor-control/actions/workflows/ci.yml/badge.svg)](https://github.com/akhadjony/ddc-monitor-control/actions/workflows/ci.yml)

Change your external monitor's own settings (brightness, contrast, colour preset, display mode, input, volume and more) from a Chrome extension, without touching the buttons on the monitor. Pick a ready-made picture mode such as **Coding**, **Gaming** or **Movie**, each with a **Day** and a **Night** version, and let it switch between them automatically at the times you choose.

<p align="center"><img src="docs/screenshot-modes.jpg" alt="The extension's Modes tab, controlling a Dell U3425WE" width="420"></p>

**Get it:** the extension from the [Chrome Web Store](https://chromewebstore.google.com/detail/ddc-monitor-control/eglcnfgfmammkfcckcfndnhkephakjmf), plus a free helper app from this repository. See [Installation](#installation).

> [!IMPORTANT]
> **Works on Apple Silicon Macs (M1 and later), Linux and Windows 10/11.**
> Intel Macs and ChromeOS are **not** supported. On a Mac, the helper app talks to the monitor through the display controller built into M-series chips, and that path doesn't exist on Intel Macs. The installer checks this and stops on unsupported machines.

---

## Contents

- [What you need](#what-you-need)
- [Installation](#installation)
  - [Install on macOS](#install-on-macos)
  - [Install on Linux](#install-on-linux)
  - [Install on Windows](#install-on-windows)
- [Using the extension](#using-the-extension)
  - [The popup](#the-popup)
  - [Modes tab](#modes-tab)
  - [Picture tab](#picture-tab)
  - [System tab](#system-tab)
  - [Advanced tab](#advanced-tab)
  - [Info tab](#info-tab)
- [Which monitors work](#which-monitors-work)
- [Troubleshooting](#troubleshooting)
- [Updating and uninstalling](#updating-and-uninstalling)
- [How it works](#how-it-works)
- [Privacy and permissions](#privacy-and-permissions)
- [Development](#development)
- [License](#license)

---

## What you need

**Supported platforms**

| | macOS | Linux | Windows |
|---|---|---|---|
| **Computer** | A Mac with an Apple Silicon chip (M1, M2, M3, M4 or later) | An x86-64 or arm64 computer | An x64 PC |
| **System** | macOS 12 Monterey or later | A kernel with the `i2c-dev` driver (standard on most distributions) | Windows 10 or 11 |
| **Build tools** | Apple's command line developer tools, used once to build the helper. Run `xcode-select --install` if you don't have them; the installer tells you if they're missing. | A C compiler and `make`, used once to build the helper: `sudo apt install build-essential` (Debian, Ubuntu) or `sudo dnf install gcc make` (Fedora) | None. The installer downloads a ready-made helper. |

**On every platform**

| | |
|---|---|
| **Browser** | Google Chrome. The installer also registers the helper for other Chromium-based browsers it knows (Chromium, Brave, Microsoft Edge, and Chrome Beta/Dev/Canary or Vivaldi depending on the platform), but only Chrome has been tested. On Linux, use Chrome's `.deb` or `.rpm` package: Chrome or Chromium from **Flatpak or Snap can't start the helper**. |
| **Monitor** | An external monitor with **DDC/CI** switched on (most monitors from the last ten years have it). See [Which monitors work](#which-monitors-work). |

Not sure which chip your Mac has? Click the Apple menu → **About This Mac** and look for "Chip: Apple M…".

---

## Installation

Installation has two parts: the **Chrome extension** you click on, from the Chrome Web Store, and a small **helper app** that talks to the monitor, from this repository. Browsers can't reach display hardware by themselves, so the extension asks the helper to do it.

1. [Add the extension to Chrome](#add-the-extension-to-chrome).
2. Install the helper: [on macOS](#install-on-macos), [on Linux](#install-on-linux) or [on Windows](#install-on-windows).
3. [Check that it works](#check-that-it-works).

### Add the extension to Chrome

Open **[DDC Monitor Control on the Chrome Web Store](https://chromewebstore.google.com/detail/ddc-monitor-control/eglcnfgfmammkfcckcfndnhkephakjmf)**, click **Add to Chrome**, then **Add extension**. Click the puzzle-piece icon in Chrome's toolbar and **pin** Monitor Control so its icon is always visible.

Until the helper is installed, the popup says **Helper app not installed**. That's expected.

### Install on macOS

Get the code, then run the installer:

```bash
git clone https://github.com/akhadjony/ddc-monitor-control.git
cd ddc-monitor-control
./scripts/install.sh
```

This script:

1. checks that the Mac has an Apple Silicon chip and the build tools,
2. builds the helper app (`ddc-host`),
3. installs the helper into `~/Library/Application Support/DDCMonitorControl/`, along with a copy of the extension that's only used for [development](#loading-the-extension-unpacked),
4. registers the helper with Chrome (and the other browsers listed above, if installed) so the extension is allowed to start it,
5. does a quick scan for monitors and prints what it found.

The helper lives in its own folder, so you can move or delete the cloned folder afterwards and everything keeps working.

### Install on Linux

Use Google Chrome from its `.deb` or `.rpm` package ([google.com/chrome](https://www.google.com/chrome/)). Chrome or Chromium installed as a **Flatpak or Snap can't start the helper**, because the sandbox blocks programs outside it; the installer warns you if it finds one. Start Chrome once before installing, so it has created its settings folder.

Install a C compiler and `make`, then get the code and run the installer as your normal user (not with `sudo`):

```bash
sudo apt install build-essential git     # Debian, Ubuntu; on Fedora: sudo dnf install gcc make git
git clone https://github.com/akhadjony/ddc-monitor-control.git
cd ddc-monitor-control
./scripts/install.sh
```

This script builds the helper, installs it into `~/.local/share/DDCMonitorControl/` (or `$XDG_DATA_HOME/DDCMonitorControl/`) with a copy of the extension for development, registers it with Chrome, Chromium, Brave, Microsoft Edge and Vivaldi if their settings folders exist, checks whether you can open the I²C devices, and does a quick scan for monitors.

**I²C access.** Linux reaches the monitor through `/dev/i2c-*` devices. If the installer says the I²C driver isn't loaded, that this user may not open the I²C channels, or that a monitor needs I²C access (its scan shows `I2C_DEV_MISSING` or `I2C_PERMISSION`), run it once more with `--setup-i2c`:

```bash
./scripts/install.sh --setup-i2c
```

This asks for your password once (through `sudo`), then:

- loads the `i2c-dev` driver now and at every boot (`/etc/modules-load.d/ddc-monitor-control.conf`),
- adds a udev rule (`/etc/udev/rules.d/60-ddc-monitor-control.rules`) that lets the logged-in user open the I²C channels of graphics cards.

If the installer then says a restart is needed to finish the setup, restart the computer. If the popup still can't reach the monitor, log out and back in.

**NVIDIA proprietary driver.** If DDC/CI doesn't work with NVIDIA's own driver, two driver options sometimes help, [as documented by ddcutil](https://www.ddcutil.com/nvidia/). Create `/etc/modprobe.d/nvidia_i2c.conf` containing this line, then restart:

```
options nvidia NVreg_RegistryDwords=RMUseSwI2c=0x01;RMI2cSpeed=100
```

`grep RegistryDwords /proc/driver/nvidia/params` shows whether the options took effect.

### Install on Windows

1. On this repository's GitHub page, click **Code → Download ZIP**, then extract the ZIP.
2. In the extracted folder, open `scripts` and double-click **`install-windows.cmd`**.

The installer:

1. uses a helper you built yourself if the folder has one (`native\build\ddc-host.exe`). Otherwise it downloads `ddc-host-windows-x64.exe` from the project's [latest GitHub release](https://github.com/akhadjony/ddc-monitor-control/releases/latest) and checks its SHA-256 checksum against the release's `SHA256SUMS`; it stops if they don't match,
2. installs the helper into `%LOCALAPPDATA%\DDCMonitorControl\`,
3. registers it for your Windows user with Chrome, Chromium, Microsoft Edge, Brave and Vivaldi (no administrator rights needed),
4. does a quick scan for monitors and prints what it found.

The helper lives in its own folder, so you can delete the extracted folder afterwards.

**Building the helper yourself.** Install [MSYS2](https://www.msys2.org/), open the **MSYS2 UCRT64** terminal and run:

```bash
pacman -S --needed make mingw-w64-ucrt-x86_64-gcc
cd "/c/path/to/ddc-monitor-control" # your copy of the project; keep the quotes if it has spaces
make -C native                      # builds native/build/ddc-host.exe
```

Then double-click `scripts\install-windows.cmd` as above. It installs the helper you just built instead of downloading one.

### Check that it works

Click the Monitor Control icon, or **Try again** if the popup is already open. Within a couple of seconds you should see your monitor's name with a green dot and **DDC/CI connected**. If you see something else, go to [Troubleshooting](#troubleshooting).

---

## Using the extension

### The popup

- **Monitor name and status dot.** Green means the monitor answers DDC/CI and can be controlled.
- **↻ Rescan** looks for monitors again. Use it after plugging in a monitor, changing cables or waking the monitor from sleep.
- **⧉ Open in a tab** opens the same controls in a full browser tab, which is easier for longer sessions.
- **Several monitors?** Choose which one to control under **Info → Displays**. Each monitor keeps its own current mode and Undo history; saved custom modes are shared.

The popup has five tabs: **Modes**, **Picture**, **System**, **Advanced** and **Info**.

### Modes tab

Click **Day** or **Night** under a mode. Applying takes one to three seconds. Every change is read back from the monitor to confirm it took effect, and a line at the top tells you what was applied and anything the monitor couldn't do.

| Mode | Best for | Day | Night |
|---|---|---|---|
| **Coding** | Long sessions of text and code | 6500K colour · 60% brightness | 5000K (warmer) · 25% brightness |
| **Gaming** | Games, fast motion | Monitor's Game mode · 85% brightness | Game mode · 45% brightness |
| **Movie** | Films and video | Monitor's Movie mode · 70% brightness | Movie mode · 30% brightness |
| **Reading** | Documents, web pages | 5000K · 45% brightness | Warmest preset · 15% brightness |
| **Photo & Design** | Colour-accurate work | sRGB · 40% brightness | sRGB · 25% brightness |

All modes also set contrast to 75% and sharpness to 50% (neutral, no artificial edge enhancement).

**How modes adapt to your monitor.** Monitors offer different options, so each mode uses the closest thing your monitor has:

- Colour temperatures pick the nearest preset the monitor offers. "Warmest" picks its warmest one.
- **sRGB** falls back to 6500K if the monitor has no sRGB preset.
- **Gaming** and **Movie** use the monitor's own Game/Movie display modes. If it has none, only brightness, contrast and sharpness are set.
- Percentages are of the monitor's own range, so 60% means 60% on any monitor.
- The summaries under each button show exactly what that mode will do on **your** monitor.

#### Auto day / night

Turn on **Auto day / night** and set when **Day starts** and **Night starts** (07:00 and 19:00 by default). At those times the extension switches the monitor to the Day or Night version of the mode you last picked. For example, after you choose *Coding · Day*, it switches to *Coding · Night* at 19:00 and back at 07:00.

- If you pick a version that doesn't match the time (say *Night* at noon), auto switching leaves your choice alone until the next switch time.
- Auto switching follows the built-in modes, not your saved custom modes.
- Chrome needs to be running for switches to happen; it can have no windows open.

#### My modes

Set the picture the way you like it, then click **Save current picture** and give it a name. This saves the display mode, colour preset, brightness, contrast and sharpness, plus the red/green/blue gains when a *User* colour preset is active. Click a saved mode to apply it, or the delete button to remove it.

#### Undo

**Undo last mode change** puts back the picture you had before the last mode you applied.

### Picture tab

- **Display mode:** the monitor's own picture modes (Standard, Movie, Game…).
- **Colour preset:** colour temperatures (5000K, 6500K…), sRGB or User presets.
- **Brightness, Contrast, Sharpness:** sliders that take effect as you drag.
- **Colour gains:** red, green and blue gain (and black levels, where offered). On most monitors these only change the picture while a **User** colour preset is selected.
- **Audio:** speaker or headphone volume and mute, if the monitor has audio.

> **On Dell monitors** the display mode and colour preset are one shared setting. Choosing Game or Movie takes over the colour, and choosing a colour preset returns the display mode to Standard. The extension shows a note explaining this when it happens.

### System tab

Settings that can disrupt your work always ask for confirmation first:

- **Input source:** switches the monitor to another input. If you move it away from your computer, this screen goes dark for the computer, so switch back with the monitor's own buttons.
- **Power:** puts the monitor in standby or turns it off.
- **On-screen menu & buttons:** locks or unlocks the monitor's buttons.
- **Menu language:** the language of the monitor's on-screen menu.
- **Reset:** restores factory defaults, brightness and contrast, or colour defaults. Resets can't be undone from the extension.

### Advanced tab

This tab lists every other setting code the monitor reports, including the manufacturer's private codes (0xE0–0xFF) and codes the extension doesn't recognise. They're **read-only** by default.

**Expert mode** allows writing raw values. Manufacturers don't document these codes, so a wrong value can do unexpected things (change inputs, picture-by-picture layouts, power behaviour). Use it only if you know what a code does.

### Info tab

Shows the monitor's name, model, manufacturer, serial number, year of manufacture, how many settings it supports, and live readings such as refresh rate, firmware version and MCCS version. It also has the raw capabilities string the monitor reported and, with more than one monitor connected, the **Displays** picker.

---

## Which monitors work

The extension isn't tied to one brand or model. It asks the monitor which settings it supports and builds its controls from that list. It works with external monitors that support **DDC/CI** (the standard control channel defined by VESA's MCCS), which covers most monitors from Dell, LG, Samsung, BenQ, ASUS, Acer and others.

| Works | Doesn't work |
|---|---|
| USB-C, Thunderbolt and DisplayPort connections (most reliable) | Built-in laptop screens, such as the MacBook's |
| Monitors with DDC/CI turned on in their own menu | Apple Studio Display and Pro Display XDR (they don't use DDC/CI) |
| HDMI often works, but the built-in HDMI port on some Macs (notably the M1 Mac mini) may not pass DDC/CI, and some PC graphics drivers block it | Most TVs |
| | Many docks and hubs, and all DisplayLink adapters (they block DDC/CI) |

**Tested on:** Dell U3425WE over DisplayPort, MacBook Pro with M4 Pro, macOS 27.2, Chrome 158. Other monitors should work through the same standard but haven't been tested. Linux and Windows pass the automated tests against the simulated monitor; tests on real monitors follow the [hardware test checklist](docs/HARDWARE-TESTING.md). Reports are welcome.

---

## Troubleshooting

| What you see | What to do |
|---|---|
| **Helper app not installed** | Install the helper for your computer ([macOS](#install-on-macos), [Linux](#install-on-linux), [Windows](#install-on-windows)), then click **Try again** in the popup. If you use a browser other than Chrome, install that browser first, then re-run the installer. On Linux, Chrome from Flatpak or Snap can't start the helper: use the `.deb` or `.rpm` package. |
| **Helper app needs updating** | The helper was installed for a different copy of the extension, for example by an older version of this project. Get the latest code (`git pull`, or a new ZIP on Windows), run the installer again, then click **Try again**. |
| **This computer isn't supported** | The helper runs on macOS (Apple Silicon), Linux and Windows. ChromeOS can't run it. |
| **No external monitor** | Check the cable and that the monitor is awake, then click **↻ Rescan**. Built-in laptop screens can't be controlled this way. On Linux with the NVIDIA proprietary driver, the helper finds monitors only through their I²C channels, so also check the I²C setup and the driver options under [Install on Linux](#install-on-linux). |
| **"Your monitor won't support setting changes like that"** | The monitor didn't answer over DDC/CI. 1) Turn DDC/CI on in the monitor's own menu (on Dell: **Menu → Others → DDC/CI → On**). 2) Connect the monitor directly instead of through a dock or adapter. 3) Try a USB-C or DisplayPort cable instead of HDMI. 4) Click **↻ Rescan**. On Linux and Windows, the popup may list a more specific reason first; see the rows below. |
| **Linux:** "Linux has not loaded its I²C driver" (`detect` shows `"issue" : "I2C_DEV_MISSING"`) | The helper couldn't open this monitor's `/dev/i2c-N`: usually the `i2c-dev` driver isn't loaded, so the device doesn't exist. Run `./scripts/install.sh --setup-i2c` once (it loads the driver now and at every boot), then click **Check again**. `sudo modprobe i2c-dev` loads it until the next restart only. |
| **Linux:** "This user may not open the monitor's I²C channel" (`I2C_PERMISSION`) | Run `./scripts/install.sh --setup-i2c` once, then log out and back in. |
| **Linux:** "Another program is using the monitor's I²C channel" (`I2C_BUSY`) | Another program or a kernel driver holds the monitor's address on that channel. Close other monitor tools and click **Check again**. |
| **Linux:** "No I²C channel was found for this monitor" (`NO_I2C_BUS`) | The helper couldn't find or open an I²C channel that returns this monitor's identity (EDID), or couldn't reach the monitor's DDC/CI address on it, so it doesn't talk to the monitor at all. With the NVIDIA proprietary driver, set the driver options under [Install on Linux](#install-on-linux). Otherwise try another port or cable, and connect the monitor directly. |
| **Windows:** "Windows did not give access to this monitor's DDC/CI channel" (`NO_PHYSICAL_MONITOR`) | Windows found the monitor but gave the helper no DDC/CI handle for it. Try another cable or port (DisplayPort or USB-C rather than HDMI), and connect the monitor directly instead of through a dock. |
| A slider jumps back, or a message says **"The monitor kept … at …"** | The monitor refused the value in its current state. For example, Dell locks the colour preset while Game or Movie mode is on. |
| Red/green/blue gain does nothing | Choose a **User** colour preset first. |
| The extension shows an older version | Chrome updates extensions from the store by itself, usually within a few hours. A copy [loaded unpacked](#loading-the-extension-unpacked) needs the reload icon on its card in `chrome://extensions`. |

**Checking from a terminal.** The helper can be run directly, which shows whether the problem is the monitor or the browser:

```bash
H="$HOME/Library/Application Support/DDCMonitorControl/ddc-host"      # on macOS
# H="${XDG_DATA_HOME:-$HOME/.local/share}/DDCMonitorControl/ddc-host" # on Linux, use this line instead
"$H" --cli detect                  # monitors found, whether each answers DDC/CI, and any "issue"
"$H" --cli caps                    # the monitor's full list of supported settings
"$H" --cli get 10 12               # read brightness (0x10) and contrast (0x12)
"$H" --cli set 10 50 --verify      # set brightness to 50 and read it back
```

On Windows, in PowerShell:

```powershell
$H = "$env:LOCALAPPDATA\DDCMonitorControl\ddc-host.exe"
& $H --cli detect
& $H --cli get 10 12
```

Codes are hex: `10` is brightness and `12` is contrast. The output shows them in decimal, as `16` and `18`.

To test the helper on a real Linux or Windows computer step by step, follow the [hardware test checklist](docs/HARDWARE-TESTING.md).

---

## Updating and uninstalling

**Update:** the extension updates itself through the Chrome Web Store. To update the helper on macOS or Linux, get the latest code (`git pull`, or clone it again) and run `./scripts/install.sh`. On Windows, download a new ZIP and double-click `scripts\install-windows.cmd` again; it fetches the helper from the latest release.

Before updating or uninstalling the helper, quit every browser that uses it: while the extension is open, the browser keeps the helper running, and Windows won't let the installer replace or remove it.

**Uninstall:**

1. Right-click the Monitor Control icon in Chrome's toolbar and choose **Remove from Chrome**, or click **Remove** on its card in `chrome://extensions`.
2. On macOS or Linux, run:

   ```bash
   ./scripts/uninstall.sh
   ```

   This removes the helper, its registration in every browser, and the installed folder. On Linux, `./scripts/uninstall.sh --remove-i2c-setup` also removes the driver and udev files that `--setup-i2c` added.

   On Windows, run this in PowerShell from the project folder:

   ```powershell
   powershell -NoProfile -ExecutionPolicy Bypass -File .\scripts\uninstall.ps1
   ```

   This removes the helper's registration for every browser and the `%LOCALAPPDATA%\DDCMonitorControl` folder.

---

## How it works

```
 Chrome extension            native messaging              helper app                 monitor
 ┌──────────────────┐   JSON over stdin/stdout   ┌──────────────────┐   I²C (DDC/CI)   ┌─────────┐
 │ popup + background│ ◄───────────────────────► │     ddc-host     │ ◄──────────────► │  VCP    │
 │ modes, schedule,  │                           │   portable C     │  IOAVService,    │  codes  │
 │ undo, safety      │                           │                  │  /dev/i2c, Dxva2 │         │
 └──────────────────┘                            └──────────────────┘                  └─────────┘
```

- **The extension** (`extension/`) is the user interface plus a background worker that plans mode changes, runs the day/night schedule and keeps Undo history. It is the same on every platform, apart from the install and help texts for each one.
- **The helper** (`native/`) is started by Chrome on demand through Chrome's [native messaging](https://developer.chrome.com/docs/extensions/develop/concepts/native-messaging). It finds external monitors, then reads and writes their settings over the DDC/CI wire protocol (VESA MCCS "VCP codes": 0x10 brightness, 0x12 contrast, 0x14 colour preset, and so on). It retries when a monitor is busy and checks every reply's checksum. Its answers say which platform it runs on and, when a setup problem stops DDC/CI, which one.
- **Three backends** reach the monitor, one per platform, behind one interface:
  - **macOS:** on M-series Macs, the I²C channel to an external display is reachable through Apple's `IOAVService` interface. It's a private macOS interface, so a future macOS update could change it. Intel Macs use a different, older mechanism that this project doesn't implement.
  - **Linux:** the helper finds monitors through `/sys/class/drm` and talks to them over the matching `/dev/i2c-*` device. It reads the monitor's identity (EDID) first, and sends DDC/CI commands only to a channel that returned a valid one.
  - **Windows:** the helper uses the Monitor Configuration API (`Dxva2`), which handles the wire protocol itself.

  Built-in laptop screens are skipped on every platform. [docs/DDC-NOTES.md](docs/DDC-NOTES.md) has the details.

The extension's ID is fixed by the `key` in `extension/manifest.json`, and the helper only accepts requests from that ID; the installers work out the ID from the key and print it. If you fork the project and change the key, re-run the installer.

---

## Privacy and permissions

The extension asks Chrome for three permissions:

| Permission | Why |
|---|---|
| `nativeMessaging` | To talk to the helper app |
| `storage` | To remember your settings, saved modes and Undo history on this computer |
| `alarms` | To check once a minute whether it's time for the day/night switch |

It has no access to websites, makes no network requests, and sends nothing off your computer. Full details are in the [privacy policy](PRIVACY.md).

---

## Development

Want to help? [CONTRIBUTING.md](CONTRIBUTING.md) explains how to report bugs and send changes.

### Project layout

```
extension/            Chrome extension (Manifest V3)
  manifest.json
  background.js       service worker: state, modes, schedule, undo
  popup.html/.css/.js the user interface (also used for the full-tab view)
  lib/                mccs.js (setting definitions, capability parsing), modes.js (mode planner),
                      schedule.js, native-client.js (helper connection), actions.js, links.js,
                      platform.js (install and help texts for each platform)
  dev/                in-browser end-to-end self-test (not installed by default)
native/               helper app, in portable C
  src/                host_main.c (native messaging, CLI), host_core.c (commands), json.c,
                      ddc_proto.c (packets, checksums), ddc.c (retries, timing), edid.c,
                      display.c (the interface every backend implements),
                      platform_macos.c (IOAVService),
                      platform_linux.c, linux_discovery.c, linux_i2c.c (/sys/class/drm, /dev/i2c-*),
                      platform_windows.c, win_logic.c (Dxva2),
                      mock_monitor.c (simulated monitor for tests)
  tests/              C unit tests; the Linux and Windows logic runs on every OS against fakes
scripts/              install.sh, uninstall.sh (macOS and Linux),
                      install-windows.cmd, install.ps1, uninstall.ps1 (Windows),
                      record-golden.mjs, make_icons.py,
                      package-webstore.sh, set-store-key.sh, store-assets.mjs (Chrome Web Store)
tests/                Node tests (unit, integration with the helper, background worker, installers),
                      golden/ (the helper's expected output), e2e/ (Chrome end-to-end),
                      hardware.mjs (make hardware-test)
docs/                 DDC-NOTES.md (protocol details, monitor quirks),
                      HARDWARE-TESTING.md (real-monitor checklist for Linux and Windows),
                      README screenshot, webstore/ (store listing texts, images and checklist)
.github/workflows/    ci.yml (tests on macOS, Linux and Windows), release.yml (Windows helper build)
PRIVACY.md            privacy policy (linked from the store listing)
```

### Tests

You'll need Node.js 22 or later, plus the build tools for your platform from [What you need](#what-you-need). On Windows, run the commands in the MSYS2 UCRT64 terminal with `make` and `mingw-w64-ucrt-x86_64-gcc` installed, and Node.js on the `PATH`.

```bash
make test             # C tests (with AddressSanitizer/UBSan on macOS and Linux) + all Node tests; doesn't touch the monitor
make e2e              # the real extension in Chrome for Testing, against the simulated monitor
make hardware-test    # changes the real monitor's picture for about 30 seconds, then restores it
```

The Node integration tests run the real helper against a **simulated monitor**, so they pass with or without a monitor attached. GitHub Actions runs `make test` on every push to `main` and every pull request: on macOS 15 with Node 22 and macOS 26 with Node 24 (both Apple Silicon), Ubuntu 24.04 on x64 (Node 22) and arm64 (Node 24), and Windows Server 2025 (Node 22). It also runs `make e2e` on macOS, Linux and Windows, checks the shell and PowerShell scripts, and attaches the Chrome Web Store zip to each run. Pushing a tag that starts with `v` builds and tests the Windows helper, then attaches `ddc-host-windows-x64.exe` and `SHA256SUMS` to that tag's GitHub release (`.github/workflows/release.yml`; it creates a draft release if there is none). The Windows installer downloads from the latest published release. You can run the helper in simulated mode yourself:

```bash
native/build/ddc-host --mock          # a simulated Dell U3425WE
native/build/ddc-host --mock=noddc    # a monitor that doesn't answer DDC/CI
native/build/ddc-host --mock=none     # no external monitor
```

### Loading the extension unpacked

To try changes to the extension, load your working copy in place of the store version. The manifest's `key` is the store's public key, so both have the same extension ID and the helper accepts either, but Chrome can only have one of them at a time:

1. In `chrome://extensions`, click **Remove** on the store version. Removing an extension deletes its saved settings, such as custom modes.
2. Turn on **Developer mode** (switch in the top-right corner) and click **Load unpacked**.
3. Choose the `extension` folder of your clone. In the macOS folder picker, **⌘ Shift G** lets you paste a path.
4. After changing files, click the reload icon on the extension's card.

To go back, remove the unpacked copy and add the extension from the [Chrome Web Store](https://chromewebstore.google.com/detail/ddc-monitor-control/eglcnfgfmammkfcckcfndnhkephakjmf) again.

### End-to-end test in Chrome

This test clicks through the real extension UI in Chrome and checks every result on the real monitor (modes, Undo, sliders, display mode and colour preset, input confirmation, custom modes, schedule), then restores your original picture:

1. [Load the extension unpacked](#loading-the-extension-unpacked) from your clone's `extension` folder, which includes the test pages.
2. Open `chrome-extension://<extension ID>/dev/selftest.html`, using the ID shown on the extension's card, and wait for **All 15 steps passed**.

The self-test expects a Dell U3425WE, the monitor the helper's simulator copies; on other monitors some steps fail. `make e2e` runs the same self-test in Chrome for Testing against the simulated monitor, so it needs no monitor. For a real Linux or Windows computer, the [hardware test checklist](docs/HARDWARE-TESTING.md) covers installing, reading and changing a setting safely, the popup, the self-test and uninstalling.

### Publishing to the Chrome Web Store

The step-by-step checklist is in [docs/webstore/PUBLISHING.md](docs/webstore/PUBLISHING.md), and every text the dashboard asks for is in [docs/webstore/LISTING.md](docs/webstore/LISTING.md).

```bash
make webstore         # dist/ddc-monitor-control-<version>.zip, ready to upload
make store-assets     # re-renders the 1280×800 screenshots and the promo tile in docs/webstore/
```

`make store-assets` runs the real popup code in headless Chrome with data from the helper's simulated monitor, so the images always match the current UI. Run it after any UI change.

### Icons

The icons are generated by a script, with no image files to edit: `make icons`.

---

## License

[MIT](LICENSE) © 2026 Akhad Yulchiev

This project controls your monitor through the monitor's own control channel, reached on a Mac through an undocumented macOS interface, on Linux through the I²C devices and on Windows through the Monitor Configuration API. It's provided as is, without warranty: settings in the Advanced tab's Expert mode especially can change your monitor in ways the extension can't undo.
