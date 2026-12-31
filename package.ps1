# Collect what another Windows PC needs to run ArtemisWSPR, as build\ArtemisWSPR-<version>-win-x64.zip.
# Copies named items only: no logs, spots, recordings or settings from this PC.
# Run build-engine.cmd first.
$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot
$from = Join-Path $root 'build-engine\artemiswspr-engine'
$out  = Join-Path $root 'build\ArtemisWSPR'
$version = (Get-Item (Join-Path $from 'artemis-wspr-gui.exe')).VersionInfo.ProductVersion
if (-not $version) { throw 'The exe has no version number' }
$notes = Join-Path $root 'RELEASE-NOTES.md'
if (-not (Select-String -Path $notes -Pattern ('^## {0} \(' -f [regex]::Escape($version)) -Quiet)) {
    throw "RELEASE-NOTES.md has no section for version $version"
}
$zip  = "$out-$version-win-x64.zip"
$artemis = (cmd /c "`"$root\paths.cmd`" >nul && set ARTEMIS" | Where-Object { $_ -like 'ARTEMIS=*' }) -replace '^ARTEMIS='
$redist = Get-Item 'C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Redist\MSVC\14.*\x64\Microsoft.VC143.CRT' |
    Select-Object -Last 1
if (-not $redist) { throw 'Microsoft C++ runtime files not found' }

if (Test-Path $out) { Remove-Item $out -Recurse -Force }      # made by this script
New-Item -ItemType Directory $out | Out-Null
foreach ($f in 'artemis-wspr-gui.exe', 'wsprd.exe') { Copy-Item (Join-Path $from $f) $out }
Copy-Item (Join-Path $from '*.dll') $out -Exclude '*-inuse.dll'
foreach ($d in 'generic', 'iconengines', 'imageformats', 'multimedia', 'networkinformation', 'platforms', 'styles', 'tls') {
    $p = Join-Path $from $d
    if (Test-Path $p) { Copy-Item $p $out -Recurse }
}
# FFmpeg plays media files, which this app never does
Remove-Item (Join-Path $out 'multimedia\ffmpegmediaplugin.dll'), (Join-Path $out 'av*-*.dll'), (Join-Path $out 'sw*-*.dll')
Copy-Item (Join-Path $redist.FullName '*.dll') $out
Copy-Item (Join-Path $root 'docs\QUICKSTART.md') (Join-Path $out 'QUICKSTART.txt')
Copy-Item (Join-Path $root 'docs\SOURCE.txt'), (Join-Path $root 'ATTRIBUTION.md') $out
Copy-Item $notes (Join-Path $out 'RELEASE-NOTES.txt')
Copy-Item (Join-Path $artemis 'LICENSE') (Join-Path $out 'LICENSE.txt')
Copy-Item (Join-Path $artemis 'THIRD_PARTY_LICENSES') (Join-Path $out 'THIRD_PARTY_LICENSES')
New-Item -ItemType Directory (Join-Path $out 'licenses') | Out-Null
$unused = 'ASIO-SDK*', 'VST3-SDK*', 'FFmpeg*', 'ONNXRuntime*', 'DeepFilterNet*', 'Mosquitto*', 'RADAE*', 'opus-rade*',
    'whisper*', 'smartsdr-dsp*', 'libspecbleach*', 'QtKeychain*', 'SOURCE-OFFER*', 'README*'
Get-ChildItem (Join-Path $artemis 'licenses\*') -Exclude $unused | Copy-Item -Destination (Join-Path $out 'licenses')
Copy-Item (Join-Path $root 'third_party\wsprd\COPYING') (Join-Path $out 'WSPRD-COPYING.txt')
if (Test-Path $zip) { Remove-Item $zip -Force }
Compress-Archive -Path $out -DestinationPath $zip
'{0}  {1:N0} MB' -f $zip, ((Get-Item $zip).Length / 1MB)
