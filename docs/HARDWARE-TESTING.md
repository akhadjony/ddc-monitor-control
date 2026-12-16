# Test an external monitor on Linux or Windows

This checklist tests the DDC Monitor Control helper on a real Linux PC and a real Windows PC with a real monitor. The automated tests use a simulated monitor, so this is the only test on real hardware.

Test the `akhadjony/multi-os-support` branch on both computers. After the 1.1.0 release, test `main` instead. Run every command from the project folder. If the computer already has the helper installed, use a test account: the installer replaces it.

## Before you start

- Connect **one** external monitor directly, without a dock or adapter, and keep the same monitor connected throughout.
- Turn on **DDC/CI** in the monitor's own menu (on Dell: **Menu → Others → DDC/CI → On**).
- Close other monitor tools, such as brightness apps or the monitor maker's software.
- **Write down the monitor's brightness and contrast** from its own menu. If anything goes wrong, set them back from the menu.
- Start Chrome once, so it creates its settings folder.

## Linux

### 1. Install

Use Google Chrome from its `.deb` or `.rpm` package ([google.com/chrome](https://www.google.com/chrome/)). Chrome or Chromium from Snap or Flatpak can't start the helper. Run everything as your normal user, not with `sudo`.

Install a C compiler, `make` and `git`, then get the code and run the installer:

```bash
sudo apt install build-essential git      # Debian, Ubuntu; on Fedora: sudo dnf install gcc make git
git clone --branch akhadjony/multi-os-support https://github.com/akhadjony/ddc-monitor-control.git
cd ddc-monitor-control
./scripts/install.sh
```

After the release, leave out `--branch akhadjony/multi-os-support`.

**Expected:** lines starting with `›`, among them `› Registered helper for google-chrome` and `› Checking the helper can see your monitor`, then your monitor's `name` and `ddc: true`, and `Done. Extension ID: eglcnfgfmammkfcckcfndnhkephakjmf`.

If the installer says the I²C driver isn't loaded, that this user may not open the I²C channels, or that a monitor needs I²C access (`I2C_DEV_MISSING` or `I2C_PERMISSION` in its scan), read what `./scripts/install.sh --setup-i2c` does first. It asks for your password through `sudo`, loads the `i2c-dev` driver now and at every boot, and adds a udev rule that lets the logged-in user open the I²C channels of graphics cards. If the computer isn't yours, ask its owner. If you agree, run it, restart if it says so (otherwise log out and back in), and go on.

Then point a shell variable at the installed helper. The commands below use it:

```bash
helper="${XDG_DATA_HOME:-$HOME/.local/share}/DDCMonitorControl/ddc-host"
```

### 2. Find the monitor

```bash
"$helper" --cli detect
```

**Expected,** with your own monitor's values (these are made-up example values):

```json
{
  "id" : 1,
  "ok" : true,
  "result" : {
    "displays" : [
      {
        "ddc" : true,
        "index" : 0,
        "key" : "DEL-41537-1234",
        "name" : "DELL U3425WE",
        "productId" : 41537,
        "serial" : 1234,
        "serialText" : "MOCK",
        "vendor" : "DEL",
        "year" : 2024
      }
    ],
    "hostVersion" : "1.1.0",
    "mock" : false,
    "platform" : "linux"
  }
}
```

Check that:

- `platform` is `linux`, `mock` is `false` and `hostVersion` is `1.1.0`;
- the external monitor is listed with `"ddc" : true` and no `"issue"`;
- a laptop's built-in screen is **not** listed.

**Stop here** and send a report if the wrong display appears, `ddc` is `false`, or there is an `issue`. Don't go on to the steps that change settings.

### 3. Read brightness and contrast

```bash
"$helper" --cli get 10 12
```

The command takes hex codes: `10` is brightness and `12` is contrast. The answer shows them in decimal, as `16` and `18`. **Expected:**

```json
{
  "id" : 1,
  "ok" : true,
  "result" : {
    "values" : {
      "16" : {
        "code" : 16,
        "current" : 60,
        "max" : 100,
        "type" : 0
      },
      "18" : {
        "code" : 18,
        "current" : 75,
        "max" : 100,
        "type" : 0
      }
    }
  }
}
```

**Write down** brightness `current` and `max`. They should match the monitor's menu. Some monitors lock contrast or report an error for it; note that too. **Stop** if brightness can't be read.

### 4. Change brightness by one, then put it back

Use your own numbers. If the original brightness is 60, set 61 and then 60 again. If it is already at `max`, go one lower instead.

```bash
"$helper" --cli set 10 61 --verify
"$helper" --cli set 10 60 --verify
"$helper" --cli get 10
```

**Expected:** each `set` answers with `"verified" : true` and a `readback` whose `current` is the value you set. Brightness changes by one step (down, if it started at `max`), then goes back. The final `get` shows the original value. If not, set it back from the monitor's menu and stop.

### 5. The extension popup

1. In Chrome, open a **new profile** (profile icon → **Add** → **Continue without an account**). This keeps your normal profile and any store version of the extension out of the way.
2. In that profile, open `chrome://extensions`, turn on **Developer mode**, click **Load unpacked** and choose the `extension` folder of the project folder.
3. Click the puzzle-piece icon, pin **Monitor Control** and click it.

**Expected:** your monitor's name with a green dot and **DDC/CI connected**. The **Info** tab shows **Helper version 1.1.0**. On the **Picture** tab, move **Brightness** by one step and back, then confirm with `"$helper" --cli get 10` that it is at the original value again.

### 6. In-Chrome self-test (Dell U3425WE only)

**Skip this step on any other monitor.** The self-test checks this exact model and changes several picture settings. First check that `detect` shows `"name" : "DELL U3425WE"` exactly. If the name differs, write it down for the report and skip this step: the self-test would still change picture settings after the name check fails.

1. Write down the monitor's picture (preset) mode, colour preset, brightness, contrast and sharpness from its menu.
2. In the same Chrome profile, open `chrome-extension://eglcnfgfmammkfcckcfndnhkephakjmf/dev/selftest.html`.

**Expected:** **All 15 steps passed**. Whether it passed or failed, check that the picture is back to what you wrote down, and fix it from the monitor's menu if not.

### 7. Uninstall

1. Remove the unpacked extension in `chrome://extensions` and close Chrome.
2. Run `./scripts/uninstall.sh`. If you ran `--setup-i2c` only for this test, run `./scripts/uninstall.sh --remove-i2c-setup` instead, which also removes the driver and udev files.

**Expected:** `› Unregistered helper from google-chrome` and `› Removed …/DDCMonitorControl`. Then `ls "$helper"` says the file doesn't exist.

## Windows

This needs Windows 10 or 11 on an x64 PC.

### 1. Install

**Before the release,** build the helper yourself:

1. Install [MSYS2](https://www.msys2.org/) and open the **MSYS2 UCRT64** terminal from the Start menu.
2. Install the tools, get the code into `C:\ddc-monitor-control` and build:

   ```bash
   pacman -S --needed git make mingw-w64-ucrt-x86_64-gcc
   cd /c
   git clone --branch akhadjony/multi-os-support https://github.com/akhadjony/ddc-monitor-control.git
   cd ddc-monitor-control
   make -C native
   ```

   **Expected:** no errors, and the file `native/build/ddc-host.exe` exists.
3. Open **PowerShell** (not as administrator) and install that build for Chrome:

   ```powershell
   cd C:\ddc-monitor-control
   powershell -NoProfile -ExecutionPolicy Bypass -File .\scripts\install.ps1 -HostExe .\native\build\ddc-host.exe -Browsers Chrome
   ```

**After the release,** test the normal install instead: on the project's GitHub page, click **Code → Download ZIP**, extract it, and double-click `scripts\install-windows.cmd`. It downloads the helper from the latest release and checks its SHA-256 checksum. Note any warning Windows shows before it runs. Then open PowerShell in the extracted folder for the commands below.

**Expected:** `Registered helper for Chrome` (and the other browsers, with `install-windows.cmd`), a line with your monitor's name and `(DDC/CI: True)`, and `Done. Extension ID: eglcnfgfmammkfcckcfndnhkephakjmf`. If the download or the checksum check fails, stop and send the installer's output.

Then point a variable at the installed helper. The commands below use it:

```powershell
$helper = "$env:LOCALAPPDATA\DDCMonitorControl\ddc-host.exe"
```

### 2. Find the monitor

```powershell
& $helper --cli detect
```

**Expected:** the same kind of answer as in the [Linux step](#2-find-the-monitor), but with `"platform" : "windows"`. Check the same things: `mock` is `false`, `hostVersion` is `1.1.0`, the external monitor is listed with `"ddc" : true` and no `"issue"`, and a laptop's built-in screen is not listed. `vendor` is `UNK` if Windows didn't give the monitor's EDID; note that in the report.

**Stop here** and send a report if the wrong display appears, `ddc` is `false`, or there is an `issue` (on Windows, `NO_PHYSICAL_MONITOR`).

### 3. Read brightness and contrast

```powershell
& $helper --cli get 10 12
```

**Expected** as in the [Linux step](#3-read-brightness-and-contrast). **Write down** brightness `current` and `max`, and **stop** if brightness can't be read.

### 4. Change brightness by one, then put it back

Use your own numbers, as in the [Linux step](#4-change-brightness-by-one-then-put-it-back):

```powershell
& $helper --cli set 10 61 --verify
& $helper --cli set 10 60 --verify
& $helper --cli get 10
```

**Expected:** `"verified" : true` each time, and the original value at the end. If not, set it back from the monitor's menu and stop.

### 5. The extension popup

As in the [Linux step](#5-the-extension-popup): a new Chrome profile, **Load unpacked** with the project's `extension` folder, and the popup shows the monitor with **DDC/CI connected** and **Helper version 1.1.0**. Change brightness by one step, put it back and confirm with `& $helper --cli get 10`.

### 6. In-Chrome self-test (Dell U3425WE only)

As in the [Linux step](#6-in-chrome-self-test-dell-u3425we-only). **Skip it on any other monitor.** Write down the picture first, expect **All 15 steps passed**, and check the picture is restored either way.

### 7. Uninstall

1. Remove the unpacked extension in `chrome://extensions` and quit Chrome completely. If Chrome's icon is still in the taskbar's notification area, right-click it and choose **Exit**. While Chrome runs the helper, Windows won't let the uninstaller remove it.
2. In PowerShell, from the project folder:

   ```powershell
   powershell -NoProfile -ExecutionPolicy Bypass -File .\scripts\uninstall.ps1
   Test-Path $helper
   Test-Path "HKCU:\Software\Google\Chrome\NativeMessagingHosts\com.ddc_monitor_control.host"
   ```

**Expected:** both `Test-Path` lines print `False`.

## What to send back

For each computer, send:

- the commit you tested: `git rev-parse --short HEAD` in the project folder (on Windows, run it in the MSYS2 UCRT64 terminal if plain PowerShell has no `git`), or the ZIP's date, for a ZIP;
- the operating system and version, the Chrome version (from `chrome://version`) and the graphics card and driver;
- the monitor model, and the cable or dock;
- which steps passed, failed or were skipped, and whether the picture was restored;
- for the first failed step: the command, its full output, and anything the popup showed;
- the full `detect` output;
- on Linux, also the output of:

  ```bash
  ls -l /dev/i2c-*
  cat /sys/bus/i2c/devices/*/name
  ```

**Before sending, remove private details:** replace the serial number with `XXXX` in `serial`, in `serialText` and at the end of `key`, and replace your user name in any paths.
