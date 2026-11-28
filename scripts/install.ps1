# Copies every .vst3 bundle under -Source into %USERPROFILE%\VST3-Dev (no admin rights needed).
# Ships inside the build artifact, and scripts\get-latest.ps1 calls it after downloading one.
param(
    [string]$Source = $PSScriptRoot
)

$ErrorActionPreference = 'Stop'

$bundles = @(Get-ChildItem -Path $Source -Recurse -Directory -Filter '*.vst3')
if ($bundles.Count -eq 0) {
    throw "No .vst3 bundles found under $Source"
}

if (Get-Process -Name 'reaper' -ErrorAction SilentlyContinue) {
    Write-Host 'REAPER is running. Close any project using these plugins first: Windows will not overwrite a loaded DLL.'
    Read-Host 'Press Enter when that is done'
}

$target = Join-Path $env:USERPROFILE 'VST3-Dev'
New-Item -ItemType Directory -Force -Path $target | Out-Null

foreach ($bundle in $bundles) {
    # Up to 1.7.3 the bundles were named "Fancy Comp.vst3"; the same plugin under both names
    # would show twice in a host, with one ID. Remove the old one.
    if ($bundle.Name -like 'Soul *') {
        $oldBundle = Join-Path $target ('Fancy ' + $bundle.Name.Substring(5))
        if (Test-Path $oldBundle) {
            Remove-Item -Recurse -Force -Path $oldBundle
            Write-Host "Removed the old $(Split-Path -Leaf $oldBundle)"
        }
    }

    $destination = Join-Path $target $bundle.Name
    New-Item -ItemType Directory -Force -Path $destination | Out-Null
    Copy-Item -Path (Join-Path $bundle.FullName '*') -Destination $destination -Recurse -Force
    Write-Host "Installed $($bundle.Name)"
}

$toolsTarget = Join-Path $env:USERPROFILE 'VST3-Dev-Tools'

# The tools folder sits beside the bundles: directly under -Source in the release zip, one level
# down in what scripts\get-latest.ps1 downloads.
$toolsSource = Get-ChildItem -Path $Source -Recurse -Directory -Filter 'tools' | Where-Object { $_.FullName -notmatch '\.vst3' } | Select-Object -First 1
$toolsSource = if ($toolsSource) { $toolsSource.FullName } else { Join-Path $Source 'tools' }

# JUCE's AudioPluginHost, for checking sidechain and MIDI routing without a DAW.
$pluginHost = Join-Path $toolsSource 'AudioPluginHost.exe'
if (Test-Path $pluginHost) {
    New-Item -ItemType Directory -Force -Path $toolsTarget | Out-Null
    Copy-Item -Path $pluginHost -Destination $toolsTarget -Force
    Write-Host "Installed AudioPluginHost.exe in $toolsTarget"
}

# FancyBench, for measuring our plugins against others (docs/bench.md). The example test files are
# only copied if they aren't there yet, so edited ones are kept.
$bench = Join-Path $toolsSource 'FancyBench.exe'
if (Test-Path $bench) {
    New-Item -ItemType Directory -Force -Path $toolsTarget | Out-Null
    Copy-Item -Path $bench -Destination $toolsTarget -Force
    $examplesTarget = Join-Path $toolsTarget 'examples'
    New-Item -ItemType Directory -Force -Path $examplesTarget | Out-Null
    foreach ($example in @(Get-ChildItem -Path (Join-Path $toolsSource 'examples') -Filter '*.json' -ErrorAction SilentlyContinue)) {
        $destination = Join-Path $examplesTarget $example.Name
        if (-not (Test-Path $destination)) { Copy-Item -Path $example.FullName -Destination $destination }
    }
    Write-Host "Installed FancyBench.exe and its examples in $toolsTarget"
}

Write-Host 'Done - in REAPER: Options > Preferences > Plug-ins > VST > Re-scan'
