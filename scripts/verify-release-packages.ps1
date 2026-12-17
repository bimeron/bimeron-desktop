param([Parameter(Mandatory)][string]$PackageDirectory)
$ErrorActionPreference = 'Stop'
$root = (Get-Item -LiteralPath $PackageDirectory).FullName
$versionLine = @(Select-String -LiteralPath "$PSScriptRoot/../CMakeLists.txt" -Pattern '^set\(desktop_version (\d+\.\d+\.\d+)\)$')
if ($versionLine.Count -ne 1) { throw 'Expected one Desktop release version' }
$Version = $versionLine[0].Matches[0].Groups[1].Value
$manifest = @(Get-Content -LiteralPath (Join-Path $root SHA256SUMS))
$pins = Get-Content "$PSScriptRoot/../cmake/core-release.cmake"
$files = @(Get-ChildItem -LiteralPath $root -File | Where-Object Extension -in '.msi','.deb')
if ($files.Count -ne 4 -or $manifest.Count -ne 4) { throw 'Expected four packages and four checksum entries' }

function Read-MsiPayload($path, $work) {
    $installer = New-Object -ComObject WindowsInstaller.Installer
    $db = $installer.OpenDatabase($path, 0)
    $media = $db.OpenView('SELECT `Cabinet` FROM `Media`')
    [void]$media.Execute()
    $row = $media.Fetch()
    if (!$row -or $media.Fetch()) { throw 'Expected one embedded cabinet' }
    $cabinet = $row.StringData(1)
    if ($cabinet -cnotmatch '^#([\w.-]+)$') { throw 'Invalid embedded cabinet name' }
    $stream = $db.OpenView("SELECT ``Data`` FROM ``_Streams`` WHERE ``Name``='$($Matches[1])'")
    [void]$stream.Execute()
    $record = $stream.Fetch()
    if (!$record) { throw 'Missing embedded cabinet' }
    $cab = Join-Path $work 'payload.cab'
    $out = [IO.File]::Create($cab)
    try {
        $remaining = $record.DataSize(1)
        while ($remaining -gt 0) {
            $count = [Math]::Min(1048576, $remaining)
            $data = $record.ReadStream(1, $count, 1)
            if ($data.Length -ne $count) { throw 'Truncated cabinet' }
            $bytes = [Text.Encoding]::GetEncoding(28591).GetBytes($data)
            $out.Write($bytes, 0, $count)
            $remaining -= $count
        }
    } finally { $out.Dispose() }
    $view = $db.OpenView('SELECT `File`, `FileName` FROM `File`')
    [void]$view.Execute()
    $payload = @{}
    while ($row = $view.Fetch()) {
        $name = ($row.StringData(2) -split '\|')[-1]
        if ($name -in 'bimeron-core.exe','bimeron-repair.exe') {
            if ($payload.ContainsKey($name)) { throw "Duplicate MSI payload $name" }
            $payload[$name] = $row.StringData(1)
        }
    }
    foreach ($name in 'bimeron-core.exe','bimeron-repair.exe') {
        $id = $payload[$name]
        if ($id -cnotmatch '^[A-Za-z_][A-Za-z0-9_.]*$') { throw "Missing or invalid MSI payload $name" }
        & expand.exe "-F:$id" $cab $work | Out-Null
        if ($LASTEXITCODE) { throw "Cabinet extraction failed for $id" }
        (Get-FileHash -LiteralPath (Join-Path $work $id)).Hash
    }
}

foreach ($platform in 'linux','windows') {
    foreach ($arch in 'amd64','arm64') {
        $ext = if ($platform -eq 'linux') { 'deb' } else { 'msi' }
        $name = "bimeron-desktop-$Version-$platform-$arch.$ext"
        $file = @($files | Where-Object Name -ceq $name)
        $entries = @($manifest -cmatch ("^[0-9A-Fa-f]{64} [ *]" + [regex]::Escape($name) + '$'))
        if ($file.Count -ne 1 -or $entries.Count -ne 1) { throw "Missing or ambiguous package or checksum for $name" }
        $digest = (Get-FileHash -LiteralPath $file[0].FullName).Hash
        if ($digest -ne $entries[0].Substring(0,64)) { throw "Package hash mismatch for $name" }
        $key = "BIMERON_CORE_EXECUTABLE_SHA256_${platform}_$arch"
        $pattern = '^set\(' + $key + ' "([0-9a-fA-F]{64})"\)$'
        $lines = @($pins -cmatch $pattern)
        if ($lines.Count -ne 1) { throw "Missing or ambiguous pin $key" }
        $pin = [regex]::Match($lines[0], $pattern).Groups[1].Value
        if ($platform -eq 'linux') {
            $hashes = @(& python "$PSScriptRoot/read-deb-core.py" $file[0].FullName)
            if ($LASTEXITCODE) { throw "DEB payload inspection failed for $name" }
        } else {
            $work = New-Item -ItemType Directory -Path (Join-Path ([IO.Path]::GetTempPath()) ([guid]::NewGuid()))
            try { $hashes = @(Read-MsiPayload $file[0].FullName $work.FullName) }
            finally { $work.Delete($true) }
        }
        if ($hashes.Count -ne 2) { throw "Expected Core and repair hashes for $name" }
        foreach ($index in 0,1) {
            $member = @('Core','repair')[$index]
            if ($hashes[$index] -ne $pin) { throw "$member hash mismatch for $name" }
        }
        "$name SHA256=$digest Core=$($hashes[0]) repair=$($hashes[1])"
    }
}
