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
$output = New-Item -ItemType Directory -Path $OutputDirectory -Force
$workspace = (New-Item -ItemType Directory -Path (Join-Path $PSScriptRoot '.work') -Force).FullName
$staging = (New-Item -ItemType Directory -Path (Join-Path $workspace "zip-$version-$([Guid]::NewGuid())")).FullName
$targets = @(
    @{ Family = '32'; Binary = 'bin/64bit'; Source = $Obs32Plugin }
    @{ Family = '33'; Binary = '.'; Source = $Obs33Plugin }
)

try {
    foreach ($target in $targets) {
        $stagedPackage = Join-Path $staging $target.Family
        $obsData = Join-Path $stagedPackage 'obs-studio'
        $plugin = Join-Path $obsData 'plugins/downstream-keyer'
        $data = New-Item -ItemType Directory -Path (Join-Path $plugin 'data') -Force
        $binary = New-Item -ItemType Directory -Path (Join-Path $plugin $target.Binary) -Force
        $readme = Join-Path $stagedPackage 'README.md'

        Copy-Item -LiteralPath $target.Source -Destination (Join-Path $binary.FullName 'downstream-keyer.dll')
        Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'plugin/data/locale') -Destination $data.FullName -Recurse
        Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'plugin/LICENSE') -Destination (Join-Path $plugin 'DSK-LICENSE.txt')
        Copy-Item -LiteralPath $ObsLicense -Destination (Join-Path $plugin 'OBS-LICENSE.txt')
        Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'README.md') -Destination $readme

        $zip = Join-Path $output.FullName "OBS$($target.Family)-DSK-$version-Windows-x64.zip"
        Compress-Archive -LiteralPath $obsData, $readme -DestinationPath $zip -CompressionLevel Optimal -Force
        Get-Item -LiteralPath $zip
    }
} finally {
    $resolved = (Resolve-Path -LiteralPath $staging).Path
    if ([IO.Path]::GetDirectoryName($resolved) -ne $workspace) { throw 'Unexpected staging path.' }
    Remove-Item -LiteralPath $resolved -Recurse -Force
}
