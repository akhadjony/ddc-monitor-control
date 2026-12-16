#!/bin/bash
# Removes the helper and its native-messaging registrations. Remove the extension itself
# from chrome://extensions.
# Linux only:  --remove-i2c-setup  also removes the files that  install.sh --setup-i2c  added.
set -euo pipefail

HOST_NAME="com.ddc_monitor_control.host"
TEST_MODE="${DDC_INSTALL_TEST:-0}"
had_i2c_setup=0
remove_i2c_setup=0

case "$(uname -s)" in
  Darwin)
    DEST="$HOME/Library/Application Support/DDCMonitorControl"
    for browser in "Google/Chrome" "Google/Chrome Beta" "Google/Chrome Dev" "Google/Chrome Canary" "Chromium" \
                   "BraveSoftware/Brave-Browser" "Microsoft Edge"; do
      f="$HOME/Library/Application Support/$browser/NativeMessagingHosts/$HOST_NAME.json"
      if [[ -f "$f" ]]; then
        rm "$f"
        echo "› Unregistered helper from $browser"
      fi
    done
    ;;
  Linux)
    for arg in "$@"; do
      case "$arg" in
        --remove-i2c-setup) remove_i2c_setup=1 ;;
        *)
          echo "Unknown option: $arg  (the only option is --remove-i2c-setup)" >&2
          exit 1
          ;;
      esac
    done
    DEST="${XDG_DATA_HOME:-$HOME/.local/share}/DDCMonitorControl"
    I2C_RECORD="${DEST%/*}/.ddc-monitor-control-i2c" # written by install.sh --setup-i2c
    CONFIG="${XDG_CONFIG_HOME:-$HOME/.config}"
    for browser in google-chrome google-chrome-beta google-chrome-unstable chromium \
                   BraveSoftware/Brave-Browser microsoft-edge microsoft-edge-beta microsoft-edge-dev vivaldi; do
      f="$CONFIG/$browser/NativeMessagingHosts/$HOST_NAME.json"
      if [[ -f "$f" ]]; then
        rm "$f"
        echo "› Unregistered helper from $browser"
      fi
    done
    if [[ -f "$I2C_RECORD.modules" || -f "$I2C_RECORD.udev" ]]; then had_i2c_setup=1; fi
    ;;
  *)
    echo 'Use scripts\uninstall.ps1 on Windows.' >&2
    exit 1
    ;;
esac

if [[ -d "$DEST" ]]; then
  rm -r "$DEST"
  echo "› Removed $DEST"
fi

if [[ $remove_i2c_setup -eq 1 ]]; then
  if [[ $had_i2c_setup -eq 0 ]]; then
    echo "› No I²C setup from install.sh --setup-i2c was found; nothing else to remove."
  else
    SUDO=""; [[ $EUID -ne 0 ]] && SUDO=sudo
    # Runs a command as root. Test runs refuse instead, as a denied sudo would.
    as_root() {
      if [[ "$TEST_MODE" == "1" ]]; then
        echo "  (test mode: skipping system command $*)" >&2
        return 1
      fi
      ${SUDO:+"$SUDO"} "$@"
    }
    failed=0
    # Each record is removed only once its file is gone, so a failed attempt can be retried.
    for pair in modules:/etc/modules-load.d/ddc-monitor-control.conf \
                udev:/etc/udev/rules.d/60-ddc-monitor-control.rules; do
      kind="${pair%%:*}" file="${pair#*:}"
      [[ -f "$I2C_RECORD.$kind" ]] || continue
      if as_root rm -f "$file"; then
        rm -f "$I2C_RECORD.$kind"
        echo "› Removed $file"
      else
        echo "  ! Could not remove $file" >&2
        failed=1
      fi
    done
    as_root udevadm control --reload-rules || echo "  ! Could not reload udev rules" >&2
    if [[ $failed -eq 1 ]]; then
      echo "Some I²C setup files are still there. Fix the errors above, then run  ./scripts/uninstall.sh --remove-i2c-setup  again." >&2
      exit 1
    fi
  fi
elif [[ $had_i2c_setup -eq 1 ]]; then
  echo "› The I²C setup from install.sh --setup-i2c is still in place. To remove it too, run  ./scripts/uninstall.sh --remove-i2c-setup"
fi
# The curly quotes are meant as text.
# shellcheck disable=SC1111
echo "Done. Remove “DDC Monitor Control” from chrome://extensions to finish."
