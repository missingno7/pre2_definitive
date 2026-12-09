# Creates the key that signs release APKs of Prehistorik 2 Definitive. Once.
#
#   powershell -ExecutionPolicy Bypass -File android\new-release-key.ps1
#
# Writes, into the .android folder of your user profile and never into the
# repository:
#   pre2_definitive-release.jks          the key (PKCS12, RSA 4096, valid 30 years)
#   pre2_definitive-release.properties   where it is and its password, for the build
# The password is made up here, at random, and is written to that properties
# file only; it is not shown.
#
# KEEP BOTH FILES, and keep a copy somewhere safe. Android installs an update
# only when it is signed with the same key as the installed app: without this
# key no later version can replace one that people have installed.
[CmdletBinding()]
param(
    [string]$JavaHome = "",
    [string]$Folder = (Join-Path $env:USERPROFILE ".android")
)

$ErrorActionPreference = "Stop"

$store = Join-Path $Folder "pre2_definitive-release.jks"
$properties = Join-Path $Folder "pre2_definitive-release.properties"
if ((Test-Path -LiteralPath $store) -or (Test-Path -LiteralPath $properties)) {
    throw "A release key is already there ($store). It is not replaced: see the note in this script."
}

if (-not $JavaHome) {
    foreach ($c in @($env:JAVA_HOME, "C:\Program Files\Java\jdk-17", "C:\Program Files\Java\jdk-21")) {
        if ($c -and (Test-Path -LiteralPath (Join-Path $c "bin\keytool.exe"))) { $JavaHome = $c; break }
    }
}
if (-not $JavaHome) { throw "No JDK found; pass -JavaHome." }
$keytool = Join-Path $JavaHome "bin\keytool.exe"

# 32 characters from letters and digits: about 190 bits.
$alphabet = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789"
$random = [System.Security.Cryptography.RandomNumberGenerator]::Create()
$bytes = New-Object byte[] 64
$password = ""
while ($password.Length -lt 32) {
    $random.GetBytes($bytes)
    foreach ($b in $bytes) {
        # 248 is the largest multiple of 62 below 256: no character is favoured.
        if ($b -lt 248 -and $password.Length -lt 32) { $password += $alphabet[$b % 62] }
    }
}

New-Item -ItemType Directory -Force -Path $Folder | Out-Null
$env:PRE2_NEW_KEY_PASSWORD = $password
try {
    & $keytool -genkeypair -storetype PKCS12 -keystore $store -alias pre2_definitive `
        -keyalg RSA -keysize 4096 -validity 10950 -dname "CN=Prehistorik 2 Definitive" `
        -storepass:env PRE2_NEW_KEY_PASSWORD -keypass:env PRE2_NEW_KEY_PASSWORD
    if ($LASTEXITCODE -ne 0) { throw "keytool failed" }
} finally {
    Remove-Item Env:\PRE2_NEW_KEY_PASSWORD
}

@(
    "# The release key of Prehistorik 2 Definitive. Keep it, and keep it private.",
    "storeFile=$($store.Replace('\','/'))",
    "storePassword=$password",
    "keyAlias=pre2_definitive",
    "keyPassword=$password"
) | Set-Content -LiteralPath $properties -Encoding ascii

Write-Host "Key:        $store"
Write-Host "Properties: $properties"
Write-Host "Keep a copy of both files somewhere safe."
