# Builds the Windows release files from the hardened Release build in build-release
# (whole-program optimisation, BUG_HARDEN in CMakeLists.txt):
#   dist\Web Sampler\                       the clean folder people unzip
#   dist\Web-Sampler-<version>-windows.zip  that folder, zipped, for new installs
#   dist\Web-Sampler-<version>-windows.exe  the exe alone, which the updater downloads
# The folder holds Web Sampler.exe and empty Clips, Downloads, Logs, and Saves folders.
# With Clips and Saves beside it, the exe keeps its work there (see Source/PortableLayout.h).
# Run from anywhere:  pwsh packaging\windows\make-release.ps1  [-Build]
param([switch] $Build)

$ErrorActionPreference = "Stop"
$root = Resolve-Path (Join-Path $PSScriptRoot "..\..")
$buildDir = Join-Path $root "build-release"
$exe = Join-Path $buildDir "Bug_artefacts\Release\Web Sampler.exe"

$cmake = Get-Content (Join-Path $root "CMakeLists.txt") -Raw
if ($cmake -notmatch 'project\(Bug VERSION (\d+\.\d+\.\d+)') { throw "No version in CMakeLists.txt." }
$version = $Matches[1]

if ($Build) {
    $cmakeExe = "C:\Program Files\CMake\bin\cmake.exe"

    # Its own folder, so everyday builds in build\ stay quick. JUCE comes from build\ rather than a second download.
    if (-not (Test-Path (Join-Path $buildDir "CMakeCache.txt"))) {
        $juce = (Join-Path $root "build\_deps\juce-src") -replace '\\', '/'
        & $cmakeExe -S $root -B $buildDir -DBUG_HARDEN=ON "-DFETCHCONTENT_SOURCE_DIR_JUCE=$juce"
        if ($LASTEXITCODE -ne 0) { throw "Setting up build-release failed." }
    }

    & $cmakeExe --build $buildDir --config Release --target Bug -- /m /nologo /v:minimal
    if ($LASTEXITCODE -ne 0) { throw "The build failed." }
}

if (-not (Test-Path $exe)) { throw "Build the Release exe first: $exe" }

$built = (Get-Item $exe).VersionInfo.FileVersion
if ($built -ne $version) {
    throw "The exe is $built but CMakeLists.txt says $version. Delete build-release\Bug_artefacts\JuceLibraryCode\Bug_resources.rc and build again."
}

$dist = Join-Path $root "dist"
$folder = Join-Path $dist "Web Sampler"
$zip = Join-Path $dist "Web-Sampler-$version-windows.zip"
$single = Join-Path $dist "Web-Sampler-$version-windows.exe"

New-Item -ItemType Directory -Force $dist | Out-Null
if (Test-Path $folder) { Remove-Item -Recurse -Force $folder }
New-Item -ItemType Directory -Force $folder | Out-Null

Copy-Item $exe (Join-Path $folder "Web Sampler.exe")
foreach ($name in "Clips", "Downloads", "Logs", "Saves") {
    New-Item -ItemType Directory -Force (Join-Path $folder $name) | Out-Null
}

# ZipFile keeps the empty folders; Compress-Archive would drop them.
Add-Type -AssemblyName System.IO.Compression.FileSystem
if (Test-Path $zip) { Remove-Item -Force $zip }
[System.IO.Compression.ZipFile]::CreateFromDirectory($folder, $zip, [System.IO.Compression.CompressionLevel]::Optimal, $true)
Copy-Item $exe $single -Force

Write-Output "Web Sampler $version"
Write-Output "  folder: $folder"
Write-Output "  zip:    $zip"
Write-Output "  exe:    $single"
