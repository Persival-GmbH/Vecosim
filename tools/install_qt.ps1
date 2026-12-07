# SPDX-FileCopyrightText: 2026 Persival GmbH
# SPDX-License-Identifier: MPL-2.0
#
# Installs the Qt version Vecosim is built with on Windows (MSVC 2022, 64-bit); the counterpart of tools/install_qt.sh.
# No Qt account is needed: the official open-source binaries are downloaded from the public Qt online repository and
# checked against the SHA-1 checksums published next to them (this detects damaged downloads; it does not protect
# against a compromised server). Only qtbase is installed, which has all modules Vecosim uses plus windeployqt,
# together with the software OpenGL fallback (opengl32sw) and the Direct3D shader compiler that windeployqt ships.
#
# aqtinstall, used on Linux, cannot read the repository layout of Qt 6.12 for Windows yet, hence this script.
#
# Usage: tools\install_qt.ps1 [-OutputDir <dir>]     (default: $env:USERPROFILE\Qt)
# Needs 7-Zip (7z.exe on PATH or in its default folder) or a tar.exe that reads 7z archives (Windows 11).
# CMake finds the result automatically in %USERPROFILE%\Qt or C:\Qt; for other locations set QT_DIR.

param(
    [string]$OutputDir = (Join-Path $env:USERPROFILE "Qt")
)

$ErrorActionPreference = "Stop"
$ProgressPreference = "SilentlyContinue"  # the progress bar slows Invoke-WebRequest down considerably
# Windows PowerShell 5.1 may default to TLS versions that download.qt.io no longer accepts.
[Net.ServicePointManager]::SecurityProtocol = [Net.ServicePointManager]::SecurityProtocol -bor [Net.SecurityProtocolType]::Tls12

$QtVersion = "6.12.0"
$QtVersionTag = $QtVersion -replace '\.', ''
$Compiler = "msvc2022_64"
$PackageName = "qt.qt6.$QtVersionTag.win64_$Compiler"
$RepositoryUrl = "https://download.qt.io/online/qtsdkrepository/windows_x86/desktop/qt6_$QtVersionTag/qt6_${QtVersionTag}_$Compiler"
$ArchivePattern = '^(qtbase-|opengl32sw-|d3dcompiler_47-)'
$QtDir = Join-Path $OutputDir "$QtVersion\$Compiler"
$QtConfig = Join-Path $QtDir "lib\cmake\Qt6\Qt6Config.cmake"

if (Test-Path $QtConfig) {
    Write-Host "Qt $QtVersion is already installed in $QtDir"
    exit 0
}

function Get-Extractor {
    $sevenZip = Get-Command 7z -ErrorAction SilentlyContinue
    if ($sevenZip) { return @{ Kind = "7z"; Path = $sevenZip.Source } }
    $defaultSevenZip = Join-Path $env:ProgramFiles "7-Zip\7z.exe"
    if (Test-Path $defaultSevenZip) { return @{ Kind = "7z"; Path = $defaultSevenZip } }
    $tar = Get-Command tar -ErrorAction SilentlyContinue
    if ($tar) { return @{ Kind = "tar"; Path = $tar.Source } }
    throw "Neither 7-Zip nor tar was found. Install 7-Zip (https://www.7-zip.org) and run the script again."
}

function Expand-Archive7z([hashtable]$Extractor, [string]$Archive, [string]$Destination) {
    if ($Extractor.Kind -eq "7z") {
        & $Extractor.Path x -y -bso0 -bsp0 "-o$Destination" $Archive
    } else {
        & $Extractor.Path -xf $Archive -C $Destination
    }
    if ($LASTEXITCODE -ne 0) { throw "Extracting $Archive failed. Install 7-Zip (https://www.7-zip.org) and run the script again." }
}

$extractor = Get-Extractor

# Downloads a text file; Invoke-WebRequest returns bytes instead of text for some content types.
function Get-WebText([string]$Url, [string]$File) {
    Invoke-WebRequest -UseBasicParsing $Url -OutFile $File
    return Get-Content -Raw $File
}

$downloadDir = Join-Path ([System.IO.Path]::GetTempPath()) "vecosim-qt-$([guid]::NewGuid())"
New-Item -ItemType Directory -Force $downloadDir | Out-Null

Write-Host "Reading the Qt $QtVersion package list"
[xml]$updates = Get-WebText "$RepositoryUrl/Updates.xml" (Join-Path $downloadDir "Updates.xml")
$package = $updates.SelectSingleNode("/Updates/PackageUpdate[Name='$PackageName']")
if (-not $package) { throw "Package $PackageName not found in $RepositoryUrl/Updates.xml." }
$packageVersion = $package.SelectSingleNode("Version").InnerText
$archives = $package.SelectSingleNode("DownloadableArchives").InnerText -split ',\s*' | Where-Object { $_ -match $ArchivePattern }
if (@($archives).Count -eq 0) { throw "No qtbase archive found in package $PackageName." }

New-Item -ItemType Directory -Force $QtDir | Out-Null
try {
    foreach ($archive in $archives) {
        $url = "$RepositoryUrl/$PackageName/$packageVersion$archive"
        $file = Join-Path $downloadDir $archive
        Write-Host "Downloading $archive"
        Invoke-WebRequest -UseBasicParsing $url -OutFile $file
        $expectedHash = (Get-WebText "$url.sha1" "$file.sha1").Trim().Split()[0]
        $actualHash = (Get-FileHash -Algorithm SHA1 $file).Hash
        if ($actualHash -ne $expectedHash) { throw "Checksum mismatch for $archive (expected $expectedHash, got $actualHash)." }
        Expand-Archive7z $extractor $file $QtDir
    }
} finally {
    Remove-Item -Recurse -Force $downloadDir -ErrorAction SilentlyContinue
}

if (-not (Test-Path $QtConfig)) { throw "Qt was extracted, but $QtConfig is missing; the repository layout may have changed." }
Write-Host "Qt $QtVersion installed in $QtDir"
