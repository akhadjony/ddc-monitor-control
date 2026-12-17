// Per-OS help text. `os` is chrome.runtime.getPlatformInfo().os: 'mac' | 'win' | 'linux' | 'cros' | ...
import { INSTALL_URLS } from './links.js';

export const SUPPORTED = ['mac', 'linux', 'win'];

export const HELP = {
  mac: {
    where: 'on your Mac',
    installSteps: [
      'Open the install guide and download the project.',
      ['In Terminal, run ', { code: './scripts/install.sh' }, ' in the project folder.'],
    ],
    note: 'Needs an Apple Silicon Mac (M1 or later). Intel Macs are not supported.',
    noDisplay: 'Connect a monitor with a USB-C, Thunderbolt or DisplayPort cable, then try again.',
    noDdcTips: [
      'DDC/CI may be switched off in the monitor menu (often under Others → DDC/CI).',
      'Docks and DisplayLink adapters often block DDC/CI. Try a direct cable.',
      'The built-in HDMI port on some Macs does not pass DDC/CI. Try USB-C or DisplayPort.',
    ],
  },
  linux: {
    where: 'on this computer',
    installSteps: [
      'Open the install guide and download the project.',
      ['In a terminal, run ', { code: './scripts/install.sh' }, ' in the project folder (it needs gcc and make).'],
    ],
    note: 'Chrome installed from Flatpak or Snap cannot start helper apps. Use the .deb or .rpm package from google.com/chrome.',
    noDisplay: 'Connect a monitor with a DisplayPort, HDMI or USB-C cable, then try again. Laptop screens cannot be controlled.',
    noDdcTips: [
      'DDC/CI may be switched off in the monitor menu (often under Others → DDC/CI).',
      'Docks and DisplayLink adapters often block DDC/CI. Try a direct cable.',
      'With the NVIDIA proprietary driver, DDC/CI can need extra driver options; see the install guide.',
    ],
  },
  win: {
    where: 'on this PC',
    installSteps: [
      'Open the install guide and download the project as a ZIP, then extract it.',
      ['Double-click ', { code: 'scripts\\install-windows.cmd' }, ' in the extracted folder.'],
    ],
    note: 'Works on Windows 10 and 11.',
    noDisplay: 'Connect a monitor with a DisplayPort, HDMI or USB-C cable, then try again. Laptop screens cannot be controlled.',
    noDdcTips: [
      'DDC/CI may be switched off in the monitor menu (often under Others → DDC/CI).',
      'Docks and DisplayLink adapters often block DDC/CI. Try a direct cable.',
      'Some graphics drivers block DDC/CI over HDMI. Try DisplayPort or USB-C.',
    ],
  },
};

export const ISSUES = {
  I2C_DEV_MISSING: ['Linux has not loaded its I²C driver. Run ', { code: './scripts/install.sh --setup-i2c' }, ' once, or ', { code: 'sudo modprobe i2c-dev' }, '.'],
  I2C_PERMISSION: ['This user may not open the monitor’s I²C channel. Run ', { code: './scripts/install.sh --setup-i2c' }, ' once, then log out and back in.'],
  I2C_BUSY: ['Another program is using the monitor’s I²C channel. Close other monitor tools and try again.'],
  NO_I2C_BUS: ['No I²C channel was found for this monitor. With the NVIDIA proprietary driver, see the install guide.'],
  NO_PHYSICAL_MONITOR: ['Windows did not give access to this monitor’s DDC/CI channel. Try another cable or port.'],
};

/** Help for an OS; unsupported OSes (ChromeOS and others) get null. */
export function helpFor(os) {
  return SUPPORTED.includes(os) ? { ...HELP[os], installUrl: INSTALL_URLS[os] } : null;
}

/** Rich-text parts for a host issue code, or null for an unknown/empty code. */
export function issueText(code) {
  return (typeof code === 'string' && Object.hasOwn(ISSUES, code) && ISSUES[code]) || null;
}
