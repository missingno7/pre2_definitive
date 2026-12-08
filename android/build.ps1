# Builds the Prehistorik 2 Definitive debug APK (arm64-v8a).
#
#   powershell -ExecutionPolicy Bypass -File android\build.ps1
#   powershell -ExecutionPolicy Bypass -File android\build.ps1 -Install
#
# Picks a JDK 17/21 (Gradle 8.14 cannot run on JDK 25), writes local.properties
# if missing, and runs the Gradle wrapper. Needs the pinned SDL3 Android archive
# in android\deps (README.md). Nothing is downloaded when the Gradle 8.14.3
# distribution and AGP 8.13.0 are already in ~/.gradle (use -Offline).
[CmdletBinding()]
param(
    [string]$SdkRoot = $(if ($env:ANDROID_SDK_ROOT) { $env:ANDROID_SDK_ROOT }
                         elseif ($env:ANDROID_HOME) { $env:ANDROID_HOME }
                         else { "$env:LOCALAPPDATA\Android\Sdk" }),
    [string]$JavaHome = "",
    [switch]$Offline,
    [switch]$Install,
    # ABIs of the APK, comma separated (default arm64-v8a; x86_64 for the emulator on a PC).
    [string]$Abis = ""
)

$ErrorActionPreference = "Stop"
$project = $PSScriptRoot

if (-not $JavaHome) {
    $candidates = @($env:JAVA_HOME,
        "C:\Program Files\Java\jdk-17", "C:\Program Files\Java\jdk-21")
    foreach ($c in $candidates) {
        if (-not $c) { continue }
        $release = Join-Path $c "release"
        if (-not (Test-Path -LiteralPath (Join-Path $c "bin\javac.exe")) -or
            -not (Test-Path -LiteralPath $release)) { continue }
        if ((Get-Content -LiteralPath $release -Raw) -match 'JAVA_VERSION="(17|21)[."]') {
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

$gradleArgs = @("--no-daemon", "assembleDebug")
if ($Offline) { $gradleArgs += "--offline" }
if ($Abis) { $gradleArgs += "-Ppre2Abis=$Abis" }

Push-Location $project
try {
    & (Join-Path $project "gradlew.bat") @gradleArgs
    if ($LASTEXITCODE -ne 0) { throw "assembleDebug failed" }
} finally {
    Pop-Location
}

$apk = Join-Path $project "app\build\outputs\apk\debug\app-debug.apk"
Write-Host "APK=$apk"
Write-Host "SHA256=$((Get-FileHash -Algorithm SHA256 -LiteralPath $apk).Hash)"

if ($Install) {
    $adb = Join-Path $SdkRoot "platform-tools\adb.exe"
    & $adb install -r $apk
    if ($LASTEXITCODE -ne 0) { throw "adb install failed" }
    & $adb shell am start -n org.pre2.definitive/.Pre2Activity
}
