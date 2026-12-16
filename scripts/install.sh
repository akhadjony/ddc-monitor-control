#!/bin/bash
# Builds the ddc-host helper, installs it with a copy of the extension, and registers it
# as a Chrome native-messaging host. Safe to re-run (it updates the installed copy).
# Runs on Apple Silicon Macs and on Linux. On Windows, use scripts\install.ps1.
#
# Linux only:  ./scripts/install.sh --setup-i2c  also loads the i2c-dev driver and lets the
# logged-in user open monitor I²C channels (asks for your password once).
#
# DDC_INSTALL_TEST=1 is for the automated tests: it reuses native/build/ddc-host if it exists,
# never runs sudo, and checks the installed helper against its simulated monitor.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
HOST_NAME="com.ddc_monitor_control.host"
TEST_MODE="${DDC_INSTALL_TEST:-0}"

MODULES_CONF="/etc/modules-load.d/ddc-monitor-control.conf"
UDEV_RULES="/etc/udev/rules.d/60-ddc-monitor-control.rules"
UDEV_RULE_DISPLAY='SUBSYSTEM=="i2c-dev", KERNEL=="i2c-[0-9]*", ATTRS{class}=="0x030000", TAG+="uaccess"'
UDEV_RULE_OTHER_DISPLAY='SUBSYSTEM=="i2c-dev", KERNEL=="i2c-[0-9]*", ATTRS{class}=="0x038000", TAG+="uaccess"'

case "$(uname -s)" in
  Darwin) OS=macos ;;
  Linux) OS=linux ;;
  *)
    echo 'Use scripts\install.ps1 on Windows.' >&2
    exit 1
    ;;
esac

SETUP_I2C=0
if [[ "$OS" == "linux" ]]; then
  for arg in "$@"; do
    case "$arg" in
      --setup-i2c) SETUP_I2C=1 ;;
      *)
        echo "Unknown option: $arg  (the only option is --setup-i2c)" >&2
        exit 1
        ;;
    esac
  done
fi

if [[ "$OS" == "macos" ]]; then
  DEST="$HOME/Library/Application Support/DDCMonitorControl"

  # Apple Silicon only: the helper talks to monitors through the M-series display controller.
  # hw.optional.arm64 is 1 on Apple Silicon even when this shell runs under Rosetta.
  if [[ "$(sysctl -n hw.optional.arm64 2>/dev/null || echo 0)" != "1" ]]; then
    echo "DDC Monitor Control supports Apple Silicon Macs only (M1, M2, M3, M4 and later)." >&2
    echo "Intel Macs are not supported." >&2
    exit 1
  fi

  if ! xcode-select -p >/dev/null 2>&1; then
    echo "Apple's command line developer tools are needed to build the helper." >&2
    echo "Install them with:  xcode-select --install   then run this script again." >&2
    exit 1
  fi
else
  DEST="${XDG_DATA_HOME:-$HOME/.local/share}/DDCMonitorControl"
  CONFIG="${XDG_CONFIG_HOME:-$HOME/.config}"
  # Records of the system files --setup-i2c wrote (.modules, .udev). They sit next to $DEST,
  # not inside it, so uninstall.sh --remove-i2c-setup still finds them after a plain uninstall.
  I2C_RECORD="${DEST%/*}/.ddc-monitor-control-i2c"
fi

# Privileged commands run directly as root (e.g. in a container without sudo), else via sudo.
SUDO=""; [[ $EUID -ne 0 ]] && SUDO=sudo

# Runs a command as root. Test runs never use sudo.
as_root() {
  if [[ "$TEST_MODE" == "1" ]]; then
    echo "  (test mode: skipping system command $*)" >&2
    return 1
  fi
  ${SUDO:+"$SUDO"} "$@"
}

# Prints the first C compiler found, or fails.
c_compiler() {
  local c
  for c in cc gcc clang; do
    if command -v "$c" >/dev/null 2>&1; then
      echo "$c"
      return 0
    fi
  done
  return 1
}

if [[ "$TEST_MODE" == "1" && -x "$ROOT/native/build/ddc-host" ]]; then
  echo "› Using the helper already built in native/build (test mode)"
elif [[ "$OS" == "linux" ]]; then
  if ! command -v make >/dev/null 2>&1 || ! COMPILER="$(c_compiler)"; then
    echo "Install a C compiler and make first, e.g.  sudo apt install build-essential   or   sudo dnf install gcc make" >&2
    exit 1
  fi
  echo "› Building helper"
  make -s -C "$ROOT/native" CC="${CC:-$COMPILER}" >/dev/null
else
  echo "› Building helper"
  make -s -C "$ROOT/native" >/dev/null
fi

KEY="$(sed -nE 's/.*"key": *"([^"]+)".*/\1/p' "$ROOT/extension/manifest.json")"
if [[ -z "$KEY" ]]; then
  echo "extension/manifest.json has no \"key\"; cannot compute the extension ID." >&2
  exit 1
fi
sha256() {
  if [[ "$OS" == "linux" ]] && command -v sha256sum >/dev/null 2>&1; then
    sha256sum
  else
    shasum -a 256
  fi
}
EXT_ID="$(printf %s "$KEY" | base64 -d | sha256 | head -c 32 | tr '0-9a-f' 'a-p')"

echo "› Installing to $DEST"
mkdir -p "$DEST"
install -m 755 "$ROOT/native/build/ddc-host" "$DEST/ddc-host"
# extension/dev holds the in-browser self-test; ship it only when asked (INCLUDE_DEV=1).
if command -v rsync >/dev/null 2>&1; then
  if [[ "${INCLUDE_DEV:-0}" == "1" ]]; then
    rsync -a --delete "$ROOT/extension/" "$DEST/extension/"
  else
    rsync -a --delete --delete-excluded --exclude 'dev/' "$ROOT/extension/" "$DEST/extension/"
  fi
else
  # Same result without rsync: a fresh copy, minus every dev/ directory unless INCLUDE_DEV=1.
  rm -rf "$DEST/extension"
  cp -R "$ROOT/extension" "$DEST/extension"
  if [[ "${INCLUDE_DEV:-0}" != "1" ]]; then
    find "$DEST/extension" -depth -type d -name dev -exec rm -rf {} +
  fi
fi

manifest() {
  # JSON needs backslashes and double quotes in the path escaped.
  local path="$DEST/ddc-host"
  path=${path//\\/\\\\}
  path=${path//\"/\\\"}
  cat <<EOF
{
  "name": "$HOST_NAME",
  "description": "DDC Monitor Control helper",
  "path": "$path",
  "type": "stdio",
  "allowed_origins": ["chrome-extension://$EXT_ID/"]
}
EOF
}

registered=0
# Writes the manifest for one browser if its config dir exists.
register() {
  local base="$1" browser="$2"
  [[ -d "$base" ]] || return 0
  mkdir -p "$base/NativeMessagingHosts"
  manifest > "$base/NativeMessagingHosts/$HOST_NAME.json"
  echo "› Registered helper for $browser"
  registered=1
}

if [[ "$OS" == "macos" ]]; then
  for browser in "Google/Chrome" "Google/Chrome Beta" "Google/Chrome Dev" "Google/Chrome Canary" "Chromium" \
                 "BraveSoftware/Brave-Browser" "Microsoft Edge"; do
    register "$HOME/Library/Application Support/$browser" "$browser"
  done
else
  for browser in google-chrome google-chrome-beta google-chrome-unstable chromium \
                 BraveSoftware/Brave-Browser microsoft-edge microsoft-edge-beta microsoft-edge-dev vivaldi; do
    register "$CONFIG/$browser" "$browser"
  done
  # Sandboxed browsers cannot start programs outside their sandbox.
  for sandboxed in "$HOME/.var/app/com.google.Chrome" "$HOME/.var/app/org.chromium.Chromium" "$HOME/snap/chromium"; do
    if [[ -d "$sandboxed" ]]; then
      echo "Note: Chrome or Chromium installed as a Flatpak or Snap cannot start the helper." >&2
      echo "      Install the browser's .deb or .rpm package to use DDC Monitor Control." >&2
      break
    fi
  done
fi
if [[ $registered -eq 0 ]]; then
  echo "No Chromium-based browser profile found; install Chrome first." >&2
  exit 1
fi

# Loads i2c-dev now and at boot, and lets the logged-in user open the I²C channels of graphics
# cards. Each step reports its own failure and the rest still run (modprobe and udevadm often
# fail inside containers).
setup_i2c() {
  local failed=0
  echo "› Setting up I²C access"
  echo "  The helper talks to monitors over the graphics card's I²C channels. This loads the"
  echo "  i2c-dev driver now and at every boot, and adds a udev rule that lets the logged-in"
  echo "  user open those channels."
  if [[ -n "$SUDO" ]]; then echo "  sudo may ask for your password."; fi

  if ! as_root modprobe i2c-dev; then
    echo "  ! Could not load the i2c-dev driver now (modprobe failed). It loads at the next boot." >&2
  fi
  if as_root mkdir -p "$(dirname "$MODULES_CONF")" && printf 'i2c-dev\n' | as_root tee "$MODULES_CONF" >/dev/null; then
    echo "  Wrote $MODULES_CONF"
    touch "$I2C_RECORD.modules"
  else
    echo "  ! Could not write $MODULES_CONF" >&2
    failed=1
  fi
  if as_root mkdir -p "$(dirname "$UDEV_RULES")" &&
     printf '%s\n' "$UDEV_RULE_DISPLAY" "$UDEV_RULE_OTHER_DISPLAY" | as_root tee "$UDEV_RULES" >/dev/null; then
    echo "  Wrote $UDEV_RULES"
    touch "$I2C_RECORD.udev"
  else
    echo "  ! Could not write $UDEV_RULES" >&2
    failed=1
  fi
  if ! { as_root udevadm control --reload-rules && as_root udevadm trigger --subsystem-match=i2c-dev; }; then
    echo "  ! Could not reload udev rules (udevadm failed). They apply after a restart." >&2
  fi
  if [[ $failed -eq 1 ]]; then
    echo "I²C setup is incomplete. Fix the errors above, then run  ./scripts/install.sh --setup-i2c  again." >&2
    return 1
  fi
}

# Says what to do when no /dev/i2c-N exists or none is readable and writable by this user.
check_i2c() {
  local bus usable=0 found=0
  for bus in /dev/i2c-*; do
    [[ -e "$bus" ]] || continue
    found=1
    if [[ -r "$bus" && -w "$bus" ]]; then usable=1; fi
  done
  [[ $usable -eq 1 ]] && return 0
  if [[ $SETUP_I2C -eq 1 ]]; then
    echo "› No usable I²C channel yet. Restart the computer to finish the I²C setup."
  elif [[ $found -eq 0 ]]; then
    echo "› Your system has not loaded the I²C driver. Run  ./scripts/install.sh --setup-i2c  (asks for your password once)."
  else
    echo "› This user may not open the I²C channels yet. Run  ./scripts/install.sh --setup-i2c  (asks for your password once), then log out and back in."
  fi
}

if [[ "$OS" == "linux" ]]; then
  if [[ $SETUP_I2C -eq 1 ]]; then setup_i2c; fi
  check_i2c
fi

if [[ "$TEST_MODE" == "1" ]]; then
  echo "› Checking the helper against its simulated monitor (test mode)"
  detected="$("$DEST/ddc-host" --mock --cli detect)"
else
  echo "› Checking the helper can see your monitor"
  detected="$("$DEST/ddc-host" --cli detect)"
fi
printf '%s\n' "$detected" | sed -nE 's/.*"(name|ddc|issue)" : (.*[^,]),?$/    \1: \2/p'
if [[ "$OS" == "linux" && $SETUP_I2C -eq 0 && "$detected" =~ I2C_PERMISSION|I2C_DEV_MISSING ]]; then
  echo "› A monitor needs I²C access. Run  ./scripts/install.sh --setup-i2c  (asks for your password once)."
fi

cat <<EOF

Done. Extension ID: $EXT_ID

Next, add the extension to Chrome if you haven't already:
  https://chromewebstore.google.com/detail/ddc-monitor-control/eglcnfgfmammkfcckcfndnhkephakjmf
Then click its icon in the toolbar. If the popup is already open, click "Try again".

Working on the extension itself? See "Loading the extension unpacked" in the README.
EOF
