# DDC Monitor Control

[![CI](https://github.com/akhadjony/ddc-monitor-control/actions/workflows/ci.yml/badge.svg)](https://github.com/akhadjony/ddc-monitor-control/actions/workflows/ci.yml)

Change your external monitor's own settings (brightness, contrast, colour preset, display mode, input, volume and more) from a Chrome extension, without touching the buttons on the monitor. Pick a ready-made picture mode such as **Coding**, **Gaming** or **Movie**, each with a **Day** and a **Night** version, and let it switch between them automatically at the times you choose.

<p align="center"><img src="docs/screenshot-modes.jpg" alt="The extension's Modes tab, controlling a Dell U3425WE" width="420"></p>

**Get it:** the extension from the [Chrome Web Store](https://chromewebstore.google.com/detail/ddc-monitor-control/eglcnfgfmammkfcckcfndnhkephakjmf), plus a free helper app from this repository. See [Installation](#installation).

> [!IMPORTANT]
> **Apple Silicon Macs only: M1, M2, M3, M4 and later.**
> Intel Macs, Windows and Linux are **not** supported. The helper app talks to the monitor through the display controller built into M-series chips, and that path doesn't exist on other computers. The installer checks this and stops on unsupported machines.

---

## Contents

- [What you need](#what-you-need)
- [Installation](#installation)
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

| | |
|---|---|
| **Computer** | A Mac with an Apple Silicon chip (M1, M2, M3, M4 or later) |
| **macOS** | macOS 12 Monterey or later |
| **Browser** | Google Chrome. The installer also registers the helper for Chrome Beta/Dev/Canary, Chromium, Brave and Microsoft Edge if they're installed, but only Chrome has been tested. |
| **Monitor** | An external monitor with **DDC/CI** switched on (most monitors from the last ten years have it). See [Which monitors work](#which-monitors-work). |
| **Build tools** | Apple's command line developer tools, used once to build the helper. Run `xcode-select --install` if you don't have them; the installer tells you if they're missing. |

Not sure which chip you have? Click the Apple menu → **About This Mac** and look for "Chip: Apple M…".

---

## Installation

Installation has two parts: the **Chrome extension** you click on, from the Chrome Web Store, and a small **helper app** that talks to the monitor, from this repository. Browsers can't reach display hardware by themselves, so the extension asks the helper to do it.

### 1. Add the extension to Chrome

Open **[DDC Monitor Control on the Chrome Web Store](https://chromewebstore.google.com/detail/ddc-monitor-control/eglcnfgfmammkfcckcfndnhkephakjmf)**, click **Add to Chrome**, then **Add extension**. Click the puzzle-piece icon in Chrome's toolbar and **pin** Monitor Control so its icon is always visible.

Until the helper is installed, the popup says **Helper app not installed**. That's expected.

### 2. Get the code

```bash
git clone https://github.com/akhadjony/ddc-monitor-control.git
cd ddc-monitor-control
```

### 3. Install the helper

```bash
./scripts/install.sh
```

This script:

1. checks that the Mac has an Apple Silicon chip and the build tools,
2. builds the helper app (`ddc-host`),
3. installs the helper into `~/Library/Application Support/DDCMonitorControl/`, along with a copy of the extension that's only used for [development](#loading-the-extension-unpacked),
4. registers the helper with Chrome (and the other browsers listed above, if installed) so the extension is allowed to start it,
5. does a quick scan for monitors and prints what it found.

The helper lives in its own folder, so you can move or delete the cloned folder afterwards and everything keeps working.

### 4. Check that it works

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

- **Input source:** switches the monitor to another input. If you move it away from your Mac, this screen goes dark for the Mac, so switch back with the monitor's own buttons.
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
| USB-C, Thunderbolt and DisplayPort connections (most reliable) | The MacBook's built-in screen |
| Monitors with DDC/CI turned on in their own menu | Apple Studio Display and Pro Display XDR (they don't use DDC/CI) |
| HDMI often works, but the built-in HDMI port on some Macs (notably the M1 Mac mini) may not pass DDC/CI | Most TVs |
| | Many docks and hubs, and all DisplayLink adapters (they block DDC/CI) |

**Tested on:** Dell U3425WE over DisplayPort, MacBook Pro with M4 Pro, macOS 27.2, Chrome 158. Other monitors should work through the same standard but haven't been tested. Reports are welcome.

---

## Troubleshooting

| What you see | What to do |
|---|---|
| **Helper app not installed** | Run `./scripts/install.sh`, then click **Try again** in the popup. If you use a browser other than Chrome, install that browser first, then re-run the script. |
| **Helper app needs updating** | The helper was installed for a different copy of the extension, for example by an older version of this project. Get the latest code (`git pull`), run `./scripts/install.sh`, then click **Try again**. |
| **No external monitor** | Check the cable and that the monitor is awake, then click **↻ Rescan**. The MacBook's built-in screen can't be controlled this way. |
| **"Your monitor won't support setting changes like that"** | The monitor didn't answer over DDC/CI. 1) Turn DDC/CI on in the monitor's own menu (on Dell: **Menu → Others → DDC/CI → On**). 2) Connect the monitor directly instead of through a dock or adapter. 3) Try a USB-C or DisplayPort cable instead of HDMI. 4) Click **↻ Rescan**. |
| A slider jumps back, or a message says **"The monitor kept … at …"** | The monitor refused the value in its current state. For example, Dell locks the colour preset while Game or Movie mode is on. |
| Red/green/blue gain does nothing | Choose a **User** colour preset first. |
| The extension shows an older version | Chrome updates extensions from the store by itself, usually within a few hours. A copy [loaded unpacked](#loading-the-extension-unpacked) needs the reload icon on its card in `chrome://extensions`. |

**Checking from Terminal.** The helper can be run directly, which shows whether the problem is the monitor or the browser:

```bash
H="$HOME/Library/Application Support/DDCMonitorControl/ddc-host"
"$H" --cli detect                  # monitors found and whether each answers DDC/CI
"$H" --cli caps                    # the monitor's full list of supported settings
"$H" --cli get 10 12               # read brightness (0x10) and contrast (0x12)
"$H" --cli set 10 50 --verify      # set brightness to 50 and read it back
```

---

## Updating and uninstalling

**Update:** the extension updates itself through the Chrome Web Store. To update the helper, get the latest code (`git pull`, or clone it again) and run `./scripts/install.sh`.

**Uninstall:**

1. Right-click the Monitor Control icon in Chrome's toolbar and choose **Remove from Chrome**, or click **Remove** on its card in `chrome://extensions`.
2. Run:

   ```bash
   ./scripts/uninstall.sh
   ```

   This removes the helper, its registration in every browser, and the installed folder.

---

## How it works

```
 Chrome extension            native messaging              helper app                 monitor
 ┌──────────────────┐   JSON over stdin/stdout   ┌──────────────────┐   I²C (DDC/CI)   ┌─────────┐
 │ popup + background│ ◄───────────────────────► │     ddc-host     │ ◄──────────────► │  VCP    │
 │ modes, schedule,  │                           │ Objective-C + C  │  via IOAVService │  codes  │
 │ undo, safety      │                           │                  │                  │         │
 └──────────────────┘                            └──────────────────┘                  └─────────┘
```

- **The extension** (`extension/`) is the user interface plus a background worker that plans mode changes, runs the day/night schedule and keeps Undo history.
- **The helper** (`native/`) is started by Chrome on demand through Chrome's [native messaging](https://developer.chrome.com/docs/extensions/develop/concepts/native-messaging). It finds external monitors, then reads and writes their settings over the DDC/CI wire protocol (VESA MCCS "VCP codes": 0x10 brightness, 0x12 contrast, 0x14 colour preset, and so on). It retries when a monitor is busy and checks every reply's checksum.
- **Why Apple Silicon only:** on M-series Macs, the I²C channel to an external display is reachable through Apple's `IOAVService` interface. It's a private macOS interface, so a future macOS update could change it. Intel Macs use a different, older mechanism that this project doesn't implement.

The extension's ID is fixed by the `key` in `extension/manifest.json`, and the helper only accepts requests from that ID; `./scripts/install.sh` works out the ID from the key and prints it. If you fork the project and change the key, re-run the installer.

---

## Privacy and permissions

The extension asks Chrome for three permissions:

| Permission | Why |
|---|---|
| `nativeMessaging` | To talk to the helper app |
| `storage` | To remember your settings, saved modes and Undo history on this Mac |
| `alarms` | To check once a minute whether it's time for the day/night switch |

It has no access to websites, makes no network requests, and sends nothing off your Mac. Full details are in the [privacy policy](PRIVACY.md).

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
                      schedule.js, native-client.js (helper connection), actions.js, links.js
  dev/                in-browser end-to-end self-test (not installed by default)
native/               helper app
  src/                ddc_proto.c (packets, checksums), ddc.c (retries, timing),
                      iokit_displays.c (finding monitors), host.m (native messaging, CLI),
                      mock_monitor.c (simulated monitor for tests)
  tests/              C unit tests
scripts/              install.sh, uninstall.sh, make_icons.py,
                      package-webstore.sh, set-store-key.sh, store-assets.mjs (Chrome Web Store)
tests/                Node tests (unit, integration with the helper, background worker)
docs/                 DDC-NOTES.md (protocol details, monitor quirks), README screenshot,
                      webstore/ (store listing texts, images and checklist)
PRIVACY.md            privacy policy (linked from the store listing)
```

### Tests

You'll need Node.js 22 or later.

```bash
make test             # C tests (with AddressSanitizer/UBSan) + all Node tests; doesn't touch the monitor
make hardware-test    # changes the real monitor's picture for about 30 seconds, then restores it
```

The Node integration tests run the real helper against a **simulated monitor**, so they pass on any Apple Silicon Mac, with or without a monitor attached. GitHub Actions runs `make test` on every push and pull request, on Apple Silicon runners (macOS 15 with Node 22 and macOS 26 with Node 24). It also checks the shell scripts and attaches the Chrome Web Store zip to each run. You can run the helper in that mode yourself:

```bash
native/build/ddc-host --mock          # a simulated Dell U3425WE
native/build/ddc-host --mock=noddc    # a monitor that doesn't answer DDC/CI
native/build/ddc-host --mock=none     # no external monitor
```

### Loading the extension unpacked

To try changes to the extension, load your working copy in place of the store version. The manifest's `key` is the store's public key, so both have the same extension ID and the helper accepts either, but Chrome can only have one of them at a time:

1. In `chrome://extensions`, click **Remove** on the store version. Removing an extension deletes its saved settings, such as custom modes.
2. Turn on **Developer mode** (switch in the top-right corner) and click **Load unpacked**.
3. Choose the `extension` folder of your clone. In the folder picker, **⌘ Shift G** lets you paste a path.
4. After changing files, click the reload icon on the extension's card.

To go back, remove the unpacked copy and add the extension from the [Chrome Web Store](https://chromewebstore.google.com/detail/ddc-monitor-control/eglcnfgfmammkfcckcfndnhkephakjmf) again.

### End-to-end test in Chrome

This test clicks through the real extension UI in Chrome and checks every result on the real monitor (modes, Undo, sliders, display mode and colour preset, input confirmation, custom modes, schedule), then restores your original picture:

1. [Load the extension unpacked](#loading-the-extension-unpacked) from your clone's `extension` folder, which includes the test pages.
2. Open `chrome-extension://<extension ID>/dev/selftest.html`, using the ID shown on the extension's card, and wait for **All 15 steps passed**.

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

This project controls your monitor through an undocumented macOS interface and the monitor's own control channel. It's provided as is, without warranty: settings in the Advanced tab's Expert mode especially can change your monitor in ways the extension can't undo.
