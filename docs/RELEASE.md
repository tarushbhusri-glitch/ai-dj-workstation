# Releasing a new version

## Build

Every push runs `.github/workflows/windows.yml`, which builds with VS 2022 and VS 2026, runs all
tests, the GUI smoke test and the offline Autopilot set, then (on `windows-latest`):

* packages `dist/` (program, tools, user guide, licences, generated THIRD_PARTY_NOTICES.txt),
* builds `AiDjWorkstation-<version>-setup.exe` with Inno Setup (`installer/AiDjWorkstation.iss`),
* installs it silently into a temporary folder, runs the installed app's smoke test, and
  uninstalls it again.

Artifacts: `AiDjWorkstation-setup` (installer), `AiDjWorkstation-windows-x64` (portable files),
screenshots and the Autopilot demo mix.

## Steps

1. Update `VERSION` in the top-level `CMakeLists.txt` and add the changes to `CHANGELOG.md`.
2. Merge to `main`; wait for the Windows workflow to pass.
3. Download the `AiDjWorkstation-setup` artifact. Sign it (below) and test it on a clean PC.
4. Publish the installer where users download it, and its SHA-256 (`Get-FileHash setup.exe`).
5. If the build has an update feed, upload the new manifest last (so users are only told about a
   version that is already downloadable):

```json
{ "version": "1.1.0",
  "url": "https://example.com/downloads/AiDjWorkstation-1.1.0-setup.exe",
  "sha256": "<hash from step 4>",
  "notes": "One or two sentences about what changed." }
```

## Update feed

Builds have no update feed unless configured: `cmake --preset windows-vs2026 -DAIDJ_UPDATE_FEED_URL=https://example.com/aidj/update.json`.
The app checks only when the user presses *Check for updates*, accepts only HTTPS links, shows the
notes, and opens the download page in the browser. It never downloads or runs an installer by
itself (no silent updates, so a compromised server cannot push code).

## Code signing

Unsigned installers trigger Windows SmartScreen warnings. With a code-signing certificate (an EV
or OV certificate from a CA, or Azure Trusted Signing), sign the program and the installer:

```powershell
signtool sign /fd SHA256 /tr http://timestamp.digicert.com /td SHA256 /a dist\AiDjWorkstation.exe
ISCC "/Saidjsign=signtool sign /fd SHA256 /tr http://timestamp.digicert.com /td SHA256 /a `$f" /DSign installer\AiDjWorkstation.iss
```

Keep the certificate out of the repository; in CI use a secret or a signing service.
