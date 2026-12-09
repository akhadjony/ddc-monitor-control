# Publishing to the Chrome Web Store

A checklist from zero to a live listing. Copy-and-paste texts are in [LISTING.md](LISTING.md).

The store hosts only the **extension**. Users still install the **helper app** from GitHub, so the repository must be public and up to date before the listing goes live.

## Before the first upload

1. **Push the repository to GitHub as public**, at `github.com/akhadjony/ddc-monitor-control`. The extension's install-guide link, the homepage URL and the privacy policy URL all point there. If you use a different name, change `REPO_URL` in `extension/lib/links.js`, `homepage_url` in `extension/manifest.json`, and the links in `PRIVACY.md` and `LISTING.md`.
2. **Register as a Chrome Web Store developer** at <https://chrome.google.com/webstore/devconsole>. Registration has a one-time fee, and your Google account needs 2-Step Verification.
3. **Build the package:**

   ```bash
   make webstore
   ```

   This writes `dist/ddc-monitor-control-<version>.zip`, leaving out the self-test pages and the manifest's `key`. The store refuses a `key` on a new item's first upload.

## First upload

4. In the Developer Dashboard, click **New item** and upload the zip.
5. **Store listing tab:** paste the texts and upload the images listed in LISTING.md.
6. **Privacy tab:** paste the single purpose, the three permission justifications and the privacy policy URL; answer "no remote code"; tick no data categories; tick the three certifications.
7. **Distribution tab:** Free, Public, all regions.
8. **Test instructions:** paste the reviewer notes from LISTING.md.

## Make the helper accept the store's extension ID (before you submit)

The store gives the extension a new ID. The helper only answers the ID it was installed for, so the repository has to switch to the store's key:

9. **Package tab → View public key**, then copy the key.
10. Run:

    ```bash
    ./scripts/set-store-key.sh "<paste the public key>"
    ```

    It puts the key in `extension/manifest.json` and prints the new ID. Check that it matches the item ID in the dashboard's address bar.
11. Run `./scripts/install.sh`, then reload the extension in `chrome://extensions`. Your local copy now has the store's ID, so check that the popup still connects to the monitor.
12. Commit and push `extension/manifest.json`. From now on, anyone who installs the helper from GitHub gets a helper that accepts the store version.

`keys/extension-key.pem` only matched the old ID and isn't needed after this. It stays out of git either way.

## Submit

13. Click **Submit for review**. Review usually takes a few days, and extensions using `nativeMessaging` can get a closer look. You'll get an email when it's approved, or with the reason if it isn't.
14. Once it's live, add the store link to the README's Installation section.

## Publishing an update

1. Raise `"version"` in `extension/manifest.json` (every upload needs a higher version).
2. `make webstore`
3. Dashboard → your item → **Package → Upload new package**, then **Submit for review**.
4. If the update changes how the extension talks to the helper, publish the helper changes on GitHub first, so users can update the helper before the new extension reaches them.
