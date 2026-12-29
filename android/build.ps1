# Builds the Prehistorik 2 Definitive APK: the debug one (arm64-v8a), or with
# -Release the signed release one (arm64-v8a and x86_64).
#
#   powershell -ExecutionPolicy Bypass -File android\build.ps1
#   powershell -ExecutionPolicy Bypass -File android\build.ps1 -Install
#   powershell -ExecutionPolicy Bypass -File android\build.ps1 -Release
#   powershell -ExecutionPolicy Bypass -File android\build.ps1 -Release -ArmV7 -Offline
#
# Picks a JDK 17/21 (Gradle 8.14 cannot run on JDK 25), writes local.properties
# if missing, and runs the Gradle wrapper. Needs the pinned SDL3 Android archive
# in android\deps (README.md). Nothing is downloaded when the Gradle 8.14.3
# distribution and AGP 8.13.0 are already in ~/.gradle (use -Offline).
#
# -Release needs the release key (README.md, "Release build"): without it the
# script stops, because an unsigned APK cannot be installed. The signed APK is
# copied to dist\Prehistorik2Definitive-<version>-android.apk.
[CmdletBinding()]
param(
    [string]$SdkRoot = $(if ($env:ANDROID_SDK_ROOT) { $env:ANDROID_SDK_ROOT }
                         elseif ($env:ANDROID_HOME) { $env:ANDROID_HOME }
                         else { "$env:LOCALAPPDATA\Android\Sdk" }),
    [string]$JavaHome = "",
    [switch]$Offline,
    [switch]$Install,
    [switch]$Release,
    [switch]$ArmV7,
    # ABIs of the APK, comma separated (debug default arm64-v8a; x86_64 for the emulator on a PC;
    # release default arm64-v8a,x86_64).
    [string]$Abis = ""
)

$ErrorActionPreference = "Stop"
$project = $PSScriptRoot

if ($ArmV7) {
    if ($Abis) { throw "Choose either -ArmV7 or -Abis." }
    $Abis = "armeabi-v7a"
}

if (-not $JavaHome) {
    $candidates = @($env:JAVA_HOME,
        "C:\Program Files\Java\jdk-17", "C:\Program Files\Java\jdk-21")
    foreach ($c in $candidates) {
        if (-not $c) { continue }
        $jdkInfo = Join-Path $c "release"
        if (-not (Test-Path -LiteralPath (Join-Path $c "bin\javac.exe")) -or
            -not (Test-Path -LiteralPath $jdkInfo)) { continue }
        if ((Get-Content -LiteralPath $jdkInfo -Raw) -match 'JAVA_VERSION="(17|21)[."]') {
            $JavaHome = $c; break
        }
    }
}
if (-not $JavaHome) { throw "No JDK 17 or 21 found; pass -JavaHome." }
if (-not (Test-Path -LiteralPath (Join-Path $SdkRoot "platforms\android-36"))) {
    throw "Android SDK platform 36 not found under $SdkRoot"
}
$env:JAVA_HOME = $JavaHome

$localProperties = Join-Path $project "local.properties"
if (-not (Test-Path -LiteralPath $localProperties)) {
    "sdk.dir=$($SdkRoot.Replace('\','/'))" |
        Set-Content -LiteralPath $localProperties -Encoding ascii
}

$task = "assembleDebug"
if ($Release) {
    $task = "assembleRelease"
    if (-not $Abis) { $Abis = "arm64-v8a,x86_64" }
}
$gradleArgs = @("--no-daemon", $task)
if ($Offline) { $gradleArgs += "--offline" }
if ($Abis) { $gradleArgs += "-Ppre2Abis=$Abis" }

Push-Location $project
try {
    & (Join-Path $project "gradlew.bat") @gradleArgs
    if ($LASTEXITCODE -ne 0) { throw "$task failed" }
} finally {
    Pop-Location
}

if ($Release) {
    $built = Join-Path $project "app\build\outputs\apk\release\app-release.apk"
    if (-not (Test-Path -LiteralPath $built)) {
        throw "The release APK is not signed: no release key is configured (README.md, 'Release build')."
    }
    $cmake = Get-Content -LiteralPath (Join-Path $project "..\CMakeLists.txt") -Raw
    if ($cmake -notmatch 'project\(\s*pre2_definitive\s+VERSION\s+([0-9.]+)') { throw "No version in CMakeLists.txt" }
    $dist = Join-Path $project "..\dist"
    New-Item -ItemType Directory -Force -Path $dist | Out-Null
    # Keep the 32-bit tablet build separate from the standard release.
    $suffix = if ($Abis -eq "armeabi-v7a") { "-armv7" } else { "" }
    $apk = Join-Path (Resolve-Path -LiteralPath $dist) "Prehistorik2Definitive-$($Matches[1])-android$suffix.apk"
    Copy-Item -LiteralPath $built -Destination $apk -Force
} else {
    $apk = Join-Path $project "app\build\outputs\apk\debug\app-debug.apk"
}
Write-Host "APK=$apk"
Write-Host "SHA256=$((Get-FileHash -Algorithm SHA256 -LiteralPath $apk).Hash)"

if ($Install) {
    $adb = Join-Path $SdkRoot "platform-tools\adb.exe"
    & $adb install -r $apk
    if ($LASTEXITCODE -ne 0) { throw "adb install failed" }
    & $adb shell am start -n org.pre2.definitive/.Pre2Activity
}
