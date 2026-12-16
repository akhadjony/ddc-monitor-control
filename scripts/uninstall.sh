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
    CONFIG="${XDG_CONFIG_HOME:-$HOME/.config}"
    for browser in google-chrome google-chrome-beta google-chrome-unstable chromium \
                   BraveSoftware/Brave-Browser microsoft-edge microsoft-edge-beta microsoft-edge-dev vivaldi; do
      f="$CONFIG/$browser/NativeMessagingHosts/$HOST_NAME.json"
      if [[ -f "$f" ]]; then
        rm "$f"
        echo "› Unregistered helper from $browser"
      fi
    done
    if [[ -f "$DEST/.i2c-setup" ]]; then had_i2c_setup=1; fi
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
    if [[ -n "$SUDO" && "$TEST_MODE" == "1" ]]; then
      echo "  (test mode: not running sudo)" >&2
    else
      ${SUDO:+"$SUDO"} rm -f /etc/modules-load.d/ddc-monitor-control.conf /etc/udev/rules.d/60-ddc-monitor-control.rules &&
        echo "› Removed the I²C setup files" || echo "  ! Could not remove the I²C setup files" >&2
      ${SUDO:+"$SUDO"} udevadm control --reload-rules || echo "  ! Could not reload udev rules" >&2
    fi
  fi
fi
# The curly quotes are meant as text.
# shellcheck disable=SC1111
echo "Done. Remove “DDC Monitor Control” from chrome://extensions to finish."
