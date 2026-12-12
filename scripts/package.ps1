# Builds release/SmoothBoot-client-windows-x64.zip from bin/SmoothBoot.
# Run `xmake build SmoothBoot` first.
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$bin = Join-Path $root 'bin\SmoothBoot'
$stage = Join-Path $root 'release\stage\SmoothBoot'
$zip = Join-Path $root 'release\SmoothBoot-client-windows-x64.zip'

$required = 'SmoothBoot.dll', 'manifest.json', 'modmenu.json', 'icon.png'
foreach ($f in $required) {
    if (-not (Test-Path (Join-Path $bin $f))) { throw "missing $f in $bin" }
}

if (Test-Path (Join-Path $root 'release\stage')) { Remove-Item (Join-Path $root 'release\stage') -Recurse -Force }
New-Item -ItemType Directory -Force $stage | Out-Null
foreach ($f in $required) { Copy-Item (Join-Path $bin $f) $stage }
foreach ($f in 'CHANGELOG.md', 'LICENSE', 'README.md', 'README.ja.md') { Copy-Item (Join-Path $root $f) $stage }

if (Test-Path $zip) { Remove-Item $zip -Force }
# Write entries with '/' separators (Compress-Archive on Windows PowerShell 5 writes '\').
Add-Type -AssemblyName System.IO.Compression, System.IO.Compression.FileSystem
$archive = [IO.Compression.ZipFile]::Open($zip, 'Create')
try {
    foreach ($file in Get-ChildItem $stage -File) {
        $entry = 'SmoothBoot/' + $file.Name
        [IO.Compression.ZipFileExtensions]::CreateEntryFromFile($archive, $file.FullName, $entry, 'Optimal') | Out-Null
    }
} finally {
    $archive.Dispose()
}
Remove-Item (Join-Path $root 'release\stage') -Recurse -Force
Get-FileHash $zip -Algorithm SHA256 | Format-List Hash, Path
