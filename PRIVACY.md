# Privacy Policy: DDC Monitor Control

_Effective 16 December 2026_

DDC Monitor Control is a Chrome extension, with a companion helper app for macOS, Linux and Windows, that lets you view and change your external monitor's settings (brightness, contrast, colour, display mode, input and similar). This policy explains what information it handles. In short: **nothing you do with it leaves your computer.**

## What the extension handles

To work, the extension reads information **from your monitor** through the helper app on your computer:

- the monitor's name, model, manufacturer, serial number and year of manufacture, used to tell monitors apart and to show them in the Info tab;
- the list of settings the monitor supports, and their current values.

It also keeps **your own choices**:

- day/night switch times and other preferences (such as Expert mode and which monitor is selected);
- picture modes you save, the mode you last applied, and one step of Undo history;
- the tab you last had open in the popup.

## Where it is stored

All of this is stored only on your computer, in Chrome's storage for this extension. None of it is sent anywhere else.

## What is not collected

- The extension makes **no network requests**. There are no accounts, analytics, advertising, tracking or crash reports.
- It doesn't read web pages, browsing history, tabs, cookies or anything typed in websites. It has no permission to.
- It doesn't run code downloaded from the internet.
- No information is sold, shared with or transferred to anyone, including the developer.

## The helper app

The helper app runs on your computer only when Chrome starts it. It talks to Chrome over a local channel (native messaging) and to the monitor over the display cable (DDC/CI). It has no network access and keeps no logs or files of its own.

On Windows, the installer downloads the helper from this project's GitHub releases, unless you built it yourself, and checks its checksum before installing it. The download happens only while the installer runs, and GitHub's own privacy policy applies to it. The extension and the helper themselves never connect to the network.

## Links

The extension contains a link to its install guide on GitHub. That page opens only if you click the link, and GitHub's own privacy policy applies to it.

## Deleting your data

Removing the extension from Chrome deletes everything it stored. To remove the helper app as well, run `./scripts/uninstall.sh` from the project folder on macOS or Linux, or `scripts\uninstall.ps1` on Windows (see the [README](README.md#updating-and-uninstalling)).

## Changes

If this policy changes, the new version will be published in this file with a new effective date.

## Contact

Questions or concerns: open an issue at <https://github.com/akhadjony/ddc-monitor-control/issues>.
