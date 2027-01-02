# Prehistorik 2 packages

Use the [engine packager](https://github.com/missingno7/definitive_engine/blob/main/docs/devices.md) with `android/package.json`.
The public ID is `org.pre2.definitive`. Choose `--application-id org.missingno7.pre2engine`
for the tablet build. That choice defaults to ARMv7. Use `--abi` to select an ABI.
Use `--ttf-source` for the SDL_ttf variant.

Import a ZIP or folder containing the 51 required game files. An import goes to
private `gamedata`. The game still accepts an existing external `gamedata` folder
when private `gamedata` is absent.

For an update, pass `--update-from` with the previous APK and `--signing-properties`
with the existing release properties, or `--legacy-debug-keystore` with the
original debug keystore. Keep those files outside the source tree. Release
properties use `storeFile`, `storePassword`, `keyAlias` and `keyPassword`.

The GitHub workflows build the other platforms and open the release draft. Build
APK updates locally from the release checkout, then add the APKs and their
SHA-256 lines to the draft as before.
