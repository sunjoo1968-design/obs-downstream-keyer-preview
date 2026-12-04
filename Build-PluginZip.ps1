param(
    [Parameter(Mandatory)][string]$Obs32Plugin,
    [Parameter(Mandatory)][string]$Obs33Plugin,
    [Parameter(Mandatory)][string]$ObsLicense,
    [string]$OutputDirectory = (Join-Path $PSScriptRoot 'packages')
)

$ErrorActionPreference = 'Stop'
$versionDeclaration = Select-String -LiteralPath (Join-Path $PSScriptRoot 'CMakeLists.txt') -Pattern '^set\(DSK_VERSION "(\d+\.\d+\.\d+)"'
if (!$versionDeclaration) { throw 'The DSK release version is missing from CMakeLists.txt.' }
$version = $versionDeclaration.Matches[0].Groups[1].Value
$staging = New-Item -ItemType Directory -Path (Join-Path $PSScriptRoot ".work/zip-$version-$([Guid]::NewGuid())") -Force
$obsData = Join-Path $staging.FullName 'obs-studio'
$plugin = Join-Path $obsData 'plugins/downstream-keyer'
$legacy = New-Item -ItemType Directory -Path (Join-Path $plugin 'bin/64bit') -Force
$data = New-Item -ItemType Directory -Path (Join-Path $plugin 'data')
$readme = Join-Path $staging.FullName 'README.md'

Copy-Item -LiteralPath $Obs32Plugin -Destination (Join-Path $legacy.FullName 'downstream-keyer.dll')
Copy-Item -LiteralPath $Obs33Plugin -Destination (Join-Path $plugin 'downstream-keyer.dll')
Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'plugin/data/locale') -Destination $data.FullName -Recurse
Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'plugin/LICENSE') -Destination (Join-Path $plugin 'DSK-LICENSE.txt')
Copy-Item -LiteralPath $ObsLicense -Destination (Join-Path $plugin 'OBS-LICENSE.txt')
Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'README.md') -Destination $readme

$output = New-Item -ItemType Directory -Path $OutputDirectory -Force
$zip = Join-Path $output.FullName "OBS-DSK-$version-Windows-x64.zip"
Compress-Archive -LiteralPath $obsData, $readme -DestinationPath $zip -CompressionLevel Optimal -Force
Get-Item -LiteralPath $zip
