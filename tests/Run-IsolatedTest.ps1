param(
    [Parameter(Mandatory)][string]$Runtime,
    [Parameter(Mandatory)][string]$Build,
    [Parameter(Mandatory)][string]$Results,
    [ValidateSet('original', 'modified', 'removed', 'layout')][string]$Mode = 'modified',
    [string]$Ffmpeg,
    [switch]$RequireBrowserDocks,
    [switch]$InstalledRelease,
    [switch]$PreinstalledPlugin,
    [switch]$CheckCompactLabels
)

$ErrorActionPreference = 'Stop'
$runtimePath = (Resolve-Path -LiteralPath $Runtime).Path
$buildPath = (Resolve-Path -LiteralPath $Build).Path
if (!(Test-Path -LiteralPath (Join-Path $runtimePath 'portable_mode.txt'))) {
    throw 'Use a separate, disposable portable OBS runtime with portable_mode.txt.'
}
$config = Join-Path $runtimePath 'config/obs-studio'
if (Test-Path -LiteralPath $config) { throw 'Use a clean copy of the portable runtime for each test.' }
if (Test-Path -LiteralPath $Results) { throw 'Use a fresh test result directory.' }
$resultsPath = (New-Item -ItemType Directory -Path $Results).FullName
$obsExe = Join-Path $runtimePath 'bin/64bit/obs64.exe'
$moduleNames = @('sj-downstream-keyer', 'dsk-preview-test')
if ($PreinstalledPlugin -or $Mode -eq 'removed') { $moduleNames = @('dsk-preview-test') }
if ($InstalledRelease) {
    $obsExe = Join-Path $runtimePath 'OBS Studio DSK.exe'
    $installedPlugin = Join-Path $runtimePath 'dsk-preview/downstream-keyer.dll'
    if ((Get-FileHash -LiteralPath $installedPlugin).Hash -ne (Get-FileHash -LiteralPath (Join-Path $buildPath 'sj-downstream-keyer.dll')).Hash) {
        throw 'Installed DSK does not match the tested build.'
    }
    $moduleNames = @('dsk-preview-test')
}
$modern = Test-Path -LiteralPath (Join-Path $runtimePath 'core')
foreach ($name in $moduleNames) {
    $moduleRoot = if ($modern) { Join-Path $runtimePath "plugins/$name" } else { Join-Path $runtimePath 'obs-plugins/64bit' }
    $null = New-Item -ItemType Directory -Path $moduleRoot -Force
    Copy-Item -LiteralPath (Join-Path $buildPath "$name.dll") -Destination $moduleRoot -Force
    if ($name -eq 'sj-downstream-keyer') {
        $localeRoot = if ($modern) { Join-Path $moduleRoot 'data/locale' } else { Join-Path $runtimePath 'data/obs-plugins/sj-downstream-keyer/locale' }
        $null = New-Item -ItemType Directory -Path $localeRoot -Force
        Get-ChildItem -LiteralPath (Join-Path $PSScriptRoot '../plugin/data/locale') -File | Copy-Item -Destination $localeRoot -Force
    }
}

$profile = Join-Path $config 'basic/profiles/DSK Test'
$null = New-Item -ItemType Directory -Path $profile -Force
$testLanguage = if ($CheckCompactLabels) { 'ko-KR' } else { 'en-US' }
@"
[General]
FirstRun=true
LastVersion=553648128
EnableAutoUpdates=false
Language=$testLanguage
[Basic]
Profile=DSK Test
ProfileDir=DSK Test
SceneCollection=Untitled
SceneCollectionFile=Untitled
[BasicWindow]
PreviewProgramMode=false
WarnBeforeStartingStream=false
WarnBeforeStoppingStream=false
"@ | Set-Content -LiteralPath (Join-Path $config 'user.ini') -Encoding utf8
@'
[General]
Name=DSK Test
[Video]
BaseCX=640
BaseCY=360
OutputCX=640
OutputCY=360
FPSCommon=30
[Output]
Mode=Simple
[SimpleOutput]
RecQuality=Small
RecEncoder=x264
RecFormat2=mkv
'@ | Set-Content -LiteralPath (Join-Path $profile 'basic.ini') -Encoding utf8

$env:DSK_TEST_MODE = $Mode
$env:DSK_TEST_RESULT = Join-Path $resultsPath 'probe.txt'
$env:DSK_TEST_RECORDINGS = $resultsPath
if ($CheckCompactLabels) { $env:DSK_TEST_COMPACT_LABELS = '1' }
else { Remove-Item Env:DSK_TEST_COMPACT_LABELS -ErrorAction SilentlyContinue }
if ($RequireBrowserDocks) { $env:DSK_TEST_BROWSER_DOCKS = '1' }
else { Remove-Item Env:DSK_TEST_BROWSER_DOCKS -ErrorAction SilentlyContinue }
$process = Start-Process -FilePath $obsExe -ArgumentList '--portable','--multi','--disable-updater','--disable-shutdown-check','--disable-missing-files-check' -WorkingDirectory (Split-Path -Parent $obsExe) -WindowStyle Hidden -PassThru
try {
    if (!$process.WaitForExit(35000)) {
        throw "OBS did not finish the test. Partial results: $env:DSK_TEST_RESULT"
    }
    if ($process.ExitCode -ne 0) { throw "OBS exited with code $($process.ExitCode)" }
    $report = Get-Content -Raw -LiteralPath $env:DSK_TEST_RESULT
    Write-Output $report
    if ($report -match 'FAIL ' -or $report -notmatch 'EXIT event') { throw 'Runtime probe failed.' }
} finally {
    if (!$process.HasExited) {
        if ($InstalledRelease) {
            $companion = Join-Path $runtimePath 'bin/64bit/obs64-dsk.exe'
            Get-Process -Name 'obs64-dsk' -ErrorAction SilentlyContinue |
                Where-Object { $_.Path -eq $companion } | Stop-Process
        }
        Stop-Process -Id $process.Id -ErrorAction SilentlyContinue
    }
    foreach ($dir in 'logs','crashes') {
        $records = Join-Path $config $dir
        if (Test-Path -LiteralPath $records) { Copy-Item -LiteralPath $records -Destination $resultsPath -Recurse }
    }
}

if ($Mode -eq 'original') {
    if ($report -notmatch 'BASELINE 160 selections') { throw 'Original fork stress test did not finish.' }
    return
}
if ($Mode -eq 'removed') {
    if ($report -notmatch 'PASS original OBS starts after DSK removal') { throw 'Plugin removal verification failed.' }
    return
}
if ($Mode -eq 'layout') {
    if ($report -notmatch 'DOCK minimum width with two tabs: \d+ px') { throw 'Dock width measurement failed.' }
    return
}
if ($InstalledRelease) { Add-Content -LiteralPath $env:DSK_TEST_RESULT -Value 'PASS installed release launcher and private plugin' }
if ($report -notmatch 'PASS Take restores the same key' -or $report -notmatch 'PASS Off clears a live key') {
    throw 'The Remove DSK or stress test did not finish.'
}
if (!$Ffmpeg) { throw 'Provide FFmpeg to verify the recorded program pixels.' }
$recording = Get-ChildItem -LiteralPath $resultsPath -Filter '*.mkv' | Select-Object -First 1
if (!$recording) { throw 'The recording was not saved.' }
function Read-PixelFrames([int]$X, [int]$Y, [string]$Name) {
    $raw = Join-Path $resultsPath "$Name.rgb"
    & $Ffmpeg -hide_banner -loglevel error -i $recording.FullName -vf "crop=2:2:${X}:${Y},scale=1:1,format=rgb24" -an -c:v rawvideo -threads 1 -f rawvideo $raw
    if ($LASTEXITCODE -ne 0) { throw "FFmpeg failed to decode $Name." }
    return ,([IO.File]::ReadAllBytes($raw))
}
$corner = Read-PixelFrames 32 32 'key'
$background = Read-PixelFrames 400 240 'background'
if ($corner.Length % 3 -ne 0 -or $corner.Length -ne $background.Length) {
    throw 'The recording pixel samples are incomplete.'
}
$takeMarker = [regex]::Match($report, 'TAKE videoFrames=(\d+)')
$removeMarker = [regex]::Match($report, 'REMOVE videoFrames=(\d+)')
if (!$takeMarker.Success -or !$removeMarker.Success) { throw 'Recording action markers are missing.' }
$takeFrame = [int]$takeMarker.Groups[1].Value
$removeFrame = [int]$removeMarker.Groups[1].Value
$firstRed = -1
$firstBlue = -1
for ($i = 0; $i -lt $corner.Length / 3; ++$i) {
    $offset = $i * 3
    $red = $corner[$offset] -gt 170 -and $corner[$offset + 1] -lt 85
    $green = $corner[$offset + 1] -gt 170 -and $corner[$offset] -lt 85
    $blue = $corner[$offset + 2] -gt 170 -and $corner[$offset] -lt 85 -and $corner[$offset + 1] -lt 85
    if ($red -and $firstRed -lt 0) { $firstRed = $i }
    if ($blue -and $firstRed -ge 0 -and $firstBlue -lt 0) { $firstBlue = $i }
    $expectedColor = if ($firstRed -lt 0) { $green } elseif ($firstBlue -lt 0) { $red } else { $blue }
    if (!$expectedColor) {
        throw "Unexpected recording key color at frame $i."
    }
    if ($background[$offset + 2] -lt 170 -or $background[$offset] -gt 85 -or $background[$offset + 1] -gt 85) {
        throw "The background changed in the recording at frame $i."
    }
}
$frameCount = $corner.Length / 3
if ($firstRed -lt 20 -or $firstBlue - $firstRed -lt 20 -or $frameCount - $firstBlue -lt 20 -or
    [Math]::Abs($takeFrame - $firstRed) -gt 5 -or [Math]::Abs($removeFrame - $firstBlue) -gt 5) {
    throw "Recording timing mismatch: Take=$takeFrame, red=$firstRed, Remove=$removeFrame, blue=$firstBlue, total=$frameCount."
}
$outcome = "PASS recording: $firstRed green frames, $($firstBlue - $firstRed) red frames, and $($frameCount - $firstBlue) background-only frames. Take=$takeFrame, Remove=$removeFrame. Background stayed blue."
Add-Content -LiteralPath $env:DSK_TEST_RESULT -Value $outcome
Write-Output $outcome
