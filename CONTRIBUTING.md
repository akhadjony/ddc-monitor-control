# Contributing to DDC Monitor Control

Thanks for helping. Bug reports, reports about how your monitor behaves, and code changes are all welcome.

## Reporting a bug or a monitor

[Open an issue](https://github.com/akhadjony/ddc-monitor-control/issues/new) and include:

- your computer and operating system: on a Mac, the model and chip (for example MacBook Pro, M3) and macOS version; on Linux, the distribution, version and graphics card or driver (for example Ubuntu 24.04, NVIDIA proprietary); on Windows, the version (10 or 11)
- the monitor model, and how it's connected (USB-C, DisplayPort, HDMI, through a dock or adapter)
- the extension version, shown on its card in `chrome://extensions`
- what you did, what you expected, and what happened instead
- the helper's view of your monitor:

```bash
H="$HOME/Library/Application Support/DDCMonitorControl/ddc-host"      # on macOS
# H="${XDG_DATA_HOME:-$HOME/.local/share}/DDCMonitorControl/ddc-host" # on Linux, use this line instead
"$H" --cli detect
"$H" --cli caps
```

On Windows, in PowerShell:

```powershell
$H = "$env:LOCALAPPDATA\DDCMonitorControl\ddc-host.exe"
& $H --cli detect
& $H --cli caps
```

On Linux, also include the output of `ls -l /dev/i2c-*` and `cat /sys/bus/i2c/devices/*/name`.

`detect` shows your monitor's **serial number**, in `serial`, in `serialText` and at the end of `key`. Replace it with `XXXX` in all three places before posting.

A report that a monitor works fully is useful too. Include its model and the `caps` output.

## Reporting a security problem

Don't open a public issue. Use [Report a vulnerability](https://github.com/akhadjony/ddc-monitor-control/security/advisories/new) on the Security tab instead, so it can be fixed before it's public.

## Setting up for development

You need Node.js 22 or later, plus the build tools for your platform:

- **macOS:** a Mac with Apple Silicon (the macOS helper is arm64 only) and Apple's command line developer tools: `xcode-select --install`
- **Linux:** a C compiler and `make`, for example `sudo apt install build-essential`
- **Windows:** [MSYS2](https://www.msys2.org/) with `pacman -S --needed make mingw-w64-ucrt-x86_64-gcc`. Run every command below in the **MSYS2 UCRT64** terminal, with Node.js on the `PATH`.

There are no npm packages to install. Clone the repository and run the tests:

```bash
git clone https://github.com/akhadjony/ddc-monitor-control.git
cd ddc-monitor-control
make test
```

`make test` builds the helper, runs the C tests (with AddressSanitizer and UBSan on macOS and Linux), and runs all Node tests. The integration tests use the helper's simulated monitor, so they don't need a monitor attached and never change your picture. The Linux and Windows backends keep their logic in plain C that runs against fakes, so those tests run on every OS.

The [Development section of the README](README.md#development) describes the project layout, the simulated monitor (`ddc-host --mock`) and the end-to-end self-test in Chrome. [docs/DDC-NOTES.md](docs/DDC-NOTES.md) covers the wire protocol, how each platform reaches the monitor, and known monitor quirks.

## Making a change

1. For anything bigger than a small fix, open an issue first so we can agree on the approach.
2. Fork the repository and create a branch from `main`.
3. Make the change, with tests. Pure logic (the capabilities parser, the mode planner, the schedule) belongs in Node unit tests. Protocol code belongs in the C tests in `native/tests/`.
4. Run `make test`.
5. Depending on what you changed, also run:
   - **The popup:** `make store-assets`, which re-renders the store screenshots, `make e2e`, and the end-to-end self-test in Chrome (see the README).
   - **Code that talks to the monitor:** `make hardware-test` if you have a DDC/CI monitor. It changes the picture for about 30 seconds, then restores it.
   - **The Linux or Windows backend or installer:** the [hardware test checklist](docs/HARDWARE-TESTING.md) on a real computer with that system, if you have one.
6. Open a pull request and describe what changed and how you tested it.

### Ground rules

These keep the extension safe to use on someone else's monitor:

- **Never write read-only codes** (frequencies, firmware version and the like).
- **Ask before risky changes.** Changing the input, powering off, factory resets and OSD lock need a confirmation, because the screen can go black.
- **Keep unknown and manufacturer codes (0xE0–0xFF) behind Expert mode.**
- **Read every write back**, and report any setting the monitor refuses instead of ignoring it.
- **No network access.** The extension and helper don't send anything anywhere, and the [privacy policy](PRIVACY.md) promises that.
- **No new dependencies** without discussing them in an issue first.

### Adding knowledge about a monitor

Most monitors need no code: the extension builds its controls from the capabilities string each monitor reports. When a monitor needs more:

- names for settings and their values go in `extension/lib/mccs.js`
- notes on a manufacturer's undocumented codes go in its hint table, like `DELL_HINTS` in the same file
- behaviour that differs from the standard is described in [docs/DDC-NOTES.md](docs/DDC-NOTES.md). The simulated monitor in `native/src/mock_monitor.c` can reproduce it, so tests cover it.

Include the monitor's full `caps` output in the pull request.

## Commit messages and pull requests

Commits follow [Conventional Commits](https://www.conventionalcommits.org/):

```
feat(extension): remember the last tab opened in the popup
fix(native): skip displays that report no product name
docs: add a troubleshooting entry for USB-C docks
```

Types used here are `feat`, `fix`, `docs`, `test`, `build`, `ci` and `chore`. The scopes are `native` (the helper), `linux` and `windows` (one platform's backend or installer) and `extension`. Write the summary in the imperative, under about 72 characters.

Every pull request runs CI: the tests on macOS 15 with Node 22, macOS 26 with Node 24, Ubuntu 24.04 on x64 and arm64, and Windows Server 2025; the Chrome end-to-end test on macOS, Linux and Windows; and a check of the shell and PowerShell scripts. If it's your first contribution, a maintainer approves the first CI run. Pull requests are squash-merged, so each one becomes a single commit on `main`. Write the pull request title the same way as a commit message.

## License

By contributing, you agree that your contributions are licensed under the [MIT License](LICENSE), like the rest of the project.
