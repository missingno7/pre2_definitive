# Android packaging (arm64-v8a)

This Gradle project packages the repository's root `CMakeLists.txt` unchanged: on Android the
`pre2` target is a shared library named `libmain.so`, loaded by SDL's `SDLActivity`. The
engine is the same C++ code as the desktop build; the program tells Android apart with
`__ANDROID__`. `PRE2_BUILD_TOOLS`, `PRE2_BUILD_TESTS` and `PRE2_BUILD_VERIFICATION` are switched
off by the top-level `CMakeLists.txt` when `ANDROID` is set.

**Status: experimental, debug builds only, not part of a release.** The debug APK builds with the
toolchain below and was run on an Android 16 (API 36) x86_64 emulator: the missing-data message,
the start-up screens, the menu with CONTINUE and PASSWORD, the level select (a pick of expert
level 10 through the code screen), a game with the touch stick and buttons, the pause dialog from
Back, sound output opened. On a physical arm64 phone (Android 17) it was installed and started:
the game files were found, sound output opened and the first picture appeared; **nothing further
has been checked on a physical device**. The touch controls, the settings overlay and the pause dialog are the
program's own (`src/app`) and are also tested on the desktop with `--touch`.

```
android/
  build.ps1                     helper: picks a JDK, writes local.properties, runs Gradle
  settings.gradle, build.gradle Gradle and Android Gradle Plugin versions
  app/build.gradle              SDL3 AAR handling and its checksum, CMake arguments
  app/src/main/AndroidManifest.xml
  app/src/main/java/org/pre2/definitive/Pre2Activity.java
  deps/                         the SDL3 AAR goes here (git-ignored, never committed)
```

Application id and namespace: `org.pre2.definitive`. **This is a placeholder**: the project owner
has to decide it (it is in `app/build.gradle`, the manifest, the Java package folder, `build.ps1`
and this file). There is no launcher icon yet either (the system default is used).

## Toolchain

| Component | Version | Notes |
|---|---|---|
| Gradle (wrapper) | 8.14.3 | runs on JDK 17 or 21, not on JDK 25 |
| Android Gradle Plugin | 8.13.0 | |
| compileSdk / targetSdk | 36 | minSdk 21 |
| NDK | 27.0.12077973 | `ndkVersion` in `app/build.gradle` |
| CMake | 3.22.1 (SDK package) | |
| ABI | `arm64-v8a`; others with `-Ppre2Abis=` | `ANDROID_STL=c++_static`; `x86_64` for the emulator on a PC |
| SDL | 3.4.16, the official Android release AAR | below |

These are the versions the sibling project uses; the engine was checked to compile with this NDK
for arm64 (`-DPRE2_BUILD_APP=OFF`, no warnings). Gradle passes CMake `-DSDL3_DIR=<unpacked SDK>`,
`-DPRE2_BUILD_APP=ON`, `-DANDROID_STL=c++_static` and `-DANDROID_SUPPORT_FLEXIBLE_PAGE_SIZES=ON`
(16 KB memory pages; without it Android 15 and later show a compatibility warning at start), and
builds the target `pre2`. The debug APK's native code is built as `RelWithDebInfo` (optimized,
with symbols), because the debug APK is the one that gets played. The APK holds
`libmain.so`, `libSDL3.so` and the Java classes; no assets.

## SDL3: get the archive (not committed, not fetched by the build)

The build never downloads SDL. Do this once:

1. From the official SDL release page `https://github.com/libsdl-org/SDL/releases/tag/release-3.4.16`
   download the Android development archive (by the naming of earlier releases:
   `SDL3-devel-3.4.16-android.zip`) and take `SDL3-3.4.16.aar` out of it.
2. Compute its SHA-256 (`certutil -hashfile SDL3-3.4.16.aar SHA256` or `sha256sum`) and compare
   the archive's checksum with the one the release page publishes.
3. Put the AAR in `android/deps/` (or pass `-PSDL3_AAR=<path>`, or set the environment variable
   `SDL3_AAR`).
4. The build compares the AAR with the SHA-256 pinned in `app/build.gradle` (`sdl3AarSha256`)
   and fails when it differs; `-Psdl3AllowUnpinned` builds with another AAR for a private test.

| File | SHA-256 |
|---|---|
| `SDL3-devel-3.4.16-android.zip` (as published on the release page) | `e1da8d9298471ea4ab8c6d48a804c0ac5415f35f30fcf7eba61aa7357e165765` |
| `SDL3-3.4.16.aar` inside it (pinned) | `03710fc7b49cc070551446841a843840fabf2aaaaa3043cd5739292a55e4e61c` |

How the AAR is used: the Java classes (`org.libsdl.app.SDLActivity` and helpers) come in as
`implementation files(<aar>)`. For the native side, when Gradle configures the project,
`app/build.gradle` unpacks the AAR into `android/build/sdl3-android-sdk/3.4.16/` (`include/`,
`lib/<abi>/libSDL3.so`, `lib/cmake/SDL3/`), the layout the AAR's own `SDL3Config.cmake` expects,
and points `SDL3_DIR` there. Prefab is not used.

## Build and install a debug APK

Requirements: an Android SDK with `platforms;android-36`, `ndk;27.0.12077973` and
`cmake;3.22.1`, and JDK 17 or 21.

```powershell
powershell -ExecutionPolicy Bypass -File android\build.ps1            # debug APK
powershell -ExecutionPolicy Bypass -File android\build.ps1 -Offline   # no network
powershell -ExecutionPolicy Bypass -File android\build.ps1 -Install   # + adb install and start
powershell -ExecutionPolicy Bypass -File android\build.ps1 -Abis "arm64-v8a,x86_64"   # also for the emulator on a PC
```

`build.ps1` finds the SDK from `ANDROID_SDK_ROOT`, `ANDROID_HOME` or the default SDK folder
(`-SdkRoot`), and a JDK from `JAVA_HOME` or the usual install folders (`-JavaHome`). By hand:

```sh
cd android
echo sdk.dir=<path to the Android SDK> > local.properties   # git-ignored
JAVA_HOME=<JDK 17 or 21> ./gradlew assembleDebug
adb install -r app/build/outputs/apk/debug/app-debug.apk
```

Output: `android/app/build/outputs/apk/debug/app-debug.apk`. Android Studio opens the `android/`
directory; its Gradle JDK must be 17 or 21. Only debug signing exists: AGP signs `assembleDebug`
with its generated debug keystore, and `assembleRelease` produces an unsigned APK.

## Game data: nothing is bundled

**The APK contains no game data, and the build has no switch to add any.** The original files are
copyrighted and the user's own. The list of file names is in
`docs/release/PUT_GAME_FILES_HERE.txt`.

The program (`src/shell/main.cpp`) looks for `gamedata/` in, in this order, `--data`,
`PRE2_GAME_DATA`, then the app's preference folder and the app's external storage folder.
`Pre2Activity` creates the external one at start-up, with a hint file in it:

| Folder | Path on a device | Purpose |
|---|---|---|
| external app files | `/storage/emulated/0/Android/data/org.pre2.definitive/files/gamedata` | **where users put the files**: visible over USB (MTP) and to `adb push` |
| internal app files | `/data/user/0/org.pre2.definitive/files/gamedata` | the preference folder; searched first |

1. Install and start the app once: it shows a message naming the folder and the first missing
   file, and exits. The folder now exists.
2. Copy the files into the external `gamedata` folder:
   * USB: `Android/data/org.pre2.definitive/files/gamedata/` in the phone's storage. Some phones
     hide `Android/data` from MTP; use adb then.
   * adb: `adb push <folder with the files>/. /sdcard/Android/data/org.pre2.definitive/files/gamedata/`
3. Start the app again.

On the API 36 emulator the files put there with `adb push` were read by the app at once. Not
checked on a phone: if the program reports missing files although they are there, copy over USB
(MTP) or from a file manager instead, or put them in the internal folder with `adb shell run-as`. Uninstalling the app or
clearing its storage deletes these folders.

## What works and what does not

* The activity forces landscape and immersive fullscreen (bars come back on a swipe).
* Back opens the program's pause dialog (Resume, Settings, Quit; on the main menu also Continue from a level). With predictive back the
  activity hands the Back press to SDL as a key; the program traps it.
* Touch controls are on: a stick and JUMP / BASH buttons (JUMP low at the right edge, BASH
  above and inwards of it) in a game, taps and swipes on the other
  screens, a PASSWORD button on the menu and a keypad on the code screen (`README.md`,
  "Controls").
* CONTINUE on the menu opens a level select of the levels reached so far in each mode (eight
  in Beginner, which ends at the castle picture; ten in Expert); a pick types that level's code
  into the game's code screen. Progress is kept in `progress.json`
  beside `settings.json` in the app's internal files folder.
* Keyboards and gamepads go through the program's normal input layer
  (`src/platform/platform_input.cpp`); the default gamepad mapping is in `README.md`.
* No icon, no release signing, no Play Store packaging, no OBB or expansion files.

## Debugging

```sh
adb logcat -s SDL:V SDL/APP:V
adb shell run-as org.pre2.definitive ls -R files
```

The program's messages go to logcat under the tag `SDL/APP` and to `pre2.log` in the app's internal files folder (SDL's preference path,
`files/` inside `/data/user/0/org.pre2.definitive/`).

## Third-party

The Gradle wrapper files (`gradlew`, `gradlew.bat`, `gradle/wrapper/*`) are the unmodified
standard ones of Gradle 8.14.3 (Apache License 2.0).
