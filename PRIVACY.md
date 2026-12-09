# Privacy Policy: DDC Monitor Control

_Effective 9 December 2026_

DDC Monitor Control is a Chrome extension, with a companion helper app for macOS, that lets you view and change your external monitor's settings (brightness, contrast, colour, display mode, input and similar). This policy explains what information it handles. In short: **nothing you do with it leaves your Mac.**

## What the extension handles

To work, the extension reads information **from your monitor** through the helper app on your Mac:

- the monitor's name, model, manufacturer, serial number and year of manufacture, used to tell monitors apart and to show them in the Info tab;
- the list of settings the monitor supports, and their current values.

It also keeps **your own choices**:

- day/night switch times and other preferences (such as Expert mode and which monitor is selected);
- picture modes you save, the mode you last applied, and one step of Undo history;
- the tab you last had open in the popup.

## Where it is stored

All of this is stored only on your Mac, in Chrome's storage for this extension. None of it is sent anywhere else.

## What is not collected

- The extension makes **no network requests**. There are no accounts, analytics, advertising, tracking or crash reports.
- It doesn't read web pages, browsing history, tabs, cookies or anything typed in websites. It has no permission to.
- It doesn't run code downloaded from the internet.
- No information is sold, shared with or transferred to anyone, including the developer.

## The helper app

The helper app runs on your Mac only when Chrome starts it. It talks to Chrome over a local channel (native messaging) and to the monitor over the display cable (DDC/CI). It has no network access and keeps no logs or files of its own.

## Links

The extension contains a link to its install guide on GitHub. That page opens only if you click the link, and GitHub's own privacy policy applies to it.

## Deleting your data

Removing the extension from Chrome deletes everything it stored. To remove the helper app as well, run `./scripts/uninstall.sh` from the project folder (see the [README](README.md#updating-and-uninstalling)).

## Changes

If this policy changes, the new version will be published in this file with a new effective date.

## Contact

Questions or concerns: open an issue at <https://github.com/akhadjony/ddc-monitor-control/issues>.
