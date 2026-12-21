param([switch]$WindowsOnly, [string]$RetainedCoreDirectory)

$ErrorActionPreference = "Stop"

$sourceRoot = Split-Path -Parent $PSScriptRoot
$wixRoot = Join-Path $sourceRoot ".tools/wix"
$wixArchive = Join-Path $sourceRoot ".tools/wix.zip"
$distRoot = Join-Path $sourceRoot "dist"
$stageRoot = [System.IO.Path]::GetFullPath((Join-Path $sourceRoot "stage"))

if (-not $WindowsOnly) {
    if (-not (Get-Command wsl.exe -ErrorAction SilentlyContinue)) {
        throw "WSL is required for all four packages. Use -WindowsOnly for the two MSI packages."
    }
    wsl.exe -e bash -lc "true" | Out-Null
    if ($LASTEXITCODE -ne 0) {
        throw "A working WSL Linux distribution is required for all four packages. Use -WindowsOnly for the two MSI packages."
    }
    $linuxRoot = (wsl.exe -e wslpath -a $sourceRoot).Trim()
    if ($LASTEXITCODE -ne 0 -or -not $linuxRoot) { throw "Cannot locate the source directory in WSL" }
}

$corePlatform = if ($WindowsOnly) { "windows" } else { "all" }
cmake "-DBIMERON_CORE_PLATFORM=$corePlatform" -P (Join-Path $PSScriptRoot "fetch-core.cmake")
if ($LASTEXITCODE -ne 0) { throw "Core download failed" }
cmake -P (Join-Path $PSScriptRoot "fetch-geodata.cmake")
if ($LASTEXITCODE -ne 0) { throw "Database download failed" }

New-Item -ItemType Directory -Force $distRoot | Out-Null
Get-ChildItem -LiteralPath $distRoot -File | Where-Object {
    $_.Name -like "bimeron-desktop-*" -and $_.Extension -in @(".msi", ".exe", ".deb")
} | Remove-Item -Force

if (-not (Test-Path (Join-Path $wixRoot "candle.exe"))) {
    New-Item -ItemType Directory -Force $wixRoot | Out-Null
    Invoke-WebRequest `
        -Uri "https://github.com/wixtoolset/wix3/releases/download/wix3141rtm/wix314-binaries.zip" `
        -OutFile $wixArchive
    Expand-Archive -LiteralPath $wixArchive -DestinationPath $wixRoot -Force
}

$env:PATH = "$wixRoot;$env:PATH"

foreach ($preset in @("windows-amd64-release", "windows-arm64-release")) {
    $target = $preset -replace "-release$", ""
    $broker = Join-Path $sourceRoot ".tools/core/$target/bimeron.exe"
    $brokerDigest = (Get-FileHash -LiteralPath $broker -Algorithm SHA256).Hash.ToLowerInvariant()
    $retainedArchive = ""
    if ($RetainedCoreDirectory) {
        $archives = @(Get-ChildItem -LiteralPath $RetainedCoreDirectory -File -Filter "bimeron-*-$target.zip")
        if ($archives.Count -ne 1) { throw "Expected one retained Core archive for $target in $RetainedCoreDirectory" }
        $retainedArchive = $archives[0].FullName
    }
    cmake --preset $preset "-DBIMERON_RETAINED_CORE_ARCHIVE=$retainedArchive" "-DBIMERON_REPAIR_BROKER=$broker" "-DBIMERON_REPAIR_BROKER_SHA256=$brokerDigest" -DBIMERON_REQUIRE_CORE=ON "-DBIMERON_CORE_ROOT=$(Join-Path $sourceRoot '.tools/core')" `
        -DBIMERON_REQUIRE_GEODATA=ON "-DBIMERON_GEODATA_ROOT=$(Join-Path $sourceRoot '.tools/geodata')"
    if ($LASTEXITCODE -ne 0) { throw "Configure failed: $preset" }
    cmake --build --preset $preset
    if ($LASTEXITCODE -ne 0) { throw "Build failed: $preset" }
    $stagePath = [System.IO.Path]::GetFullPath((Join-Path $stageRoot ($preset -replace '-release$','')))
    if (-not $stagePath.StartsWith("$stageRoot$([System.IO.Path]::DirectorySeparatorChar)", [System.StringComparison]::OrdinalIgnoreCase)) {
        throw "Staging path is outside the project stage directory: $stagePath"
    }
    if (Test-Path -LiteralPath $stagePath) { Remove-Item -LiteralPath $stagePath -Recurse -Force }
    cmake --install (Join-Path $sourceRoot "build/$($preset -replace '-release$','')") --config Release
    if ($LASTEXITCODE -ne 0) { throw "Install failed: $preset" }
    $expectedMachine = if ($preset -eq "windows-arm64-release") { 0xAA64 } else { 0x8664 }
    foreach ($file in (Get-ChildItem -LiteralPath $stagePath -Recurse -File | Where-Object { $_.Extension -in @('.exe', '.dll') })) {
        if ($file.Extension -eq '.exe' -and
            $file.FullName.Substring($stagePath.Length + 1) -notin 'bimeron-desktop.exe', 'bimeron-core.exe', 'repair\bimeron-repair.exe') {
            throw "Unexpected executable in install payload: $($file.FullName)"
        }
        $bytes = [System.IO.File]::ReadAllBytes($file.FullName)
        if ($bytes.Length -lt 64 -or [BitConverter]::ToUInt16($bytes, 0) -ne 0x5A4D) {
            throw "Invalid PE file: $($file.FullName)"
        }
        $offset = [BitConverter]::ToInt32($bytes, 60)
        if ($offset -lt 64 -or $offset -gt $bytes.Length - 6 -or
            [BitConverter]::ToUInt32($bytes, $offset) -ne 0x4550 -or
            [BitConverter]::ToUInt16($bytes, $offset + 4) -ne $expectedMachine) {
            throw "Wrong PE architecture: $($file.FullName)"
        }
    }
    cmake "-DBIMERON_REPAIR_PAYLOAD=$stagePath/repair/bimeron-repair.exe" "-DBIMERON_REPAIR_TARGET=$target" -P "$PSScriptRoot/verify-repair-payload.cmake"
    if ($LASTEXITCODE -ne 0) { throw "Staged repair broker verification failed: $preset" }
    cpack --preset $preset -C Release
    if ($LASTEXITCODE -ne 0) { throw "Packaging failed: $preset" }
}

if (-not $WindowsOnly) {
    wsl.exe -e bash "$linuxRoot/scripts/package-linux.sh"
    if ($LASTEXITCODE -ne 0) { throw "Linux packaging failed" }
}

$cpackTemp = Join-Path $sourceRoot "dist/_CPack_Packages"
if (Test-Path $cpackTemp) {
    Remove-Item -LiteralPath $cpackTemp -Recurse -Force
}

Get-ChildItem (Join-Path $sourceRoot "dist") -File | Select-Object Name, Length
