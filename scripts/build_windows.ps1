param(
    [string]$QtPrefix = "",
    [string]$BuildDir = "",
    [switch]$Package,
    [switch]$SkipTests
)

$ErrorActionPreference = "Stop"
$RepoRoot = Split-Path -Parent $PSScriptRoot
Set-Location $RepoRoot

if (Test-Path "$RepoRoot\.buildenv\Scripts") {
    $env:PATH = "$RepoRoot\.buildenv\Scripts;$env:PATH"
}

# Auto-detect Qt 6 if not explicitly passed
if (-not $QtPrefix) {
    if ($env:CMAKE_PREFIX_PATH) {
        $QtPrefix = $env:CMAKE_PREFIX_PATH
    } else {
        $candidates = @()
        if (Test-Path "$RepoRoot\.deps\qt") {
            $candidates += Get-ChildItem "$RepoRoot\.deps\qt\*\msvc*_64" -Directory -ErrorAction SilentlyContinue
        }
        if (Test-Path "C:\Qt") {
            $candidates += Get-ChildItem "C:\Qt\6.*\msvc*_64" -Directory -ErrorAction SilentlyContinue
        }
        if ($candidates.Count -gt 0) {
            $QtPrefix = ($candidates | Sort-Object FullName -Descending | Select-Object -First 1).FullName
        }
    }
}

if (-not $QtPrefix -or -not (Test-Path $QtPrefix)) {
    throw "Qt 6 MSVC prefix not found. Pass -QtPrefix 'C:\path\to\Qt\6.x.x\msvc2022_64' or install via aqtinstall."
}

$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
if (-not (Test-Path $vswhere)) {
    throw "vswhere.exe not found. Install Visual Studio 2022 with C++ Desktop workload."
}
# Prefer VS 2022 ([17.0,18.0)) to match Qt msvc2022_64 ABI & existing CMakeCache; fall back to latest MSVC
$vsPath = & $vswhere -version "[17.0,18.0)" -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -latest -property installationPath
if (-not $vsPath) {
    $vsPath = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
}
$vcvars = Join-Path $vsPath "VC\Auxiliary\Build\vcvars64.bat"
if (-not (Test-Path $vcvars)) {
    throw "vcvars64.bat not found at $vcvars"
}

if (-not $BuildDir) {
    $BuildDir = "$RepoRoot\build\win-release"
}
$cmd = "call `"$vcvars`" && cmake -S `"$RepoRoot`" -B `"$BuildDir`" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=`"$QtPrefix`" && cmake --build `"$BuildDir`""
if (-not $SkipTests) {
    $cmd += " && ctest --test-dir `"$BuildDir`" --output-on-failure"
}
if ($Package) {
    $cmd += " && cpack --config `"$BuildDir\CPackConfig.cmake`" -B `"$RepoRoot\dist`""
    $portableBuild = "$BuildDir\portable_tools"
    $stageDir = "$portableBuild\stage-$([Guid]::NewGuid().ToString('N'))"
    $cmd += " && cmake --install ""$BuildDir"" --prefix ""$stageDir"""
    $cmd += " && rc /nologo /i ""$RepoRoot\packaging"" /fo `"$portableBuild\openamk.res`" `"$RepoRoot\packaging\openamk.rc`""
    $cmd += " && cl /nologo /std:c++20 /O2 /MT /EHsc /W4 /utf-8 `"$RepoRoot\packaging\portable_launcher.cpp`" `"$portableBuild\openamk.res`" /Fo`"$portableBuild\\`" /Fe`"$portableBuild\portable_stub.exe`" /link /SUBSYSTEM:WINDOWS cabinet.lib shell32.lib user32.lib ole32.lib"
    $cmd += " && cl /nologo /std:c++20 /O2 /MT /EHsc /W4 /utf-8 `"$RepoRoot\packaging\portable_packer.cpp`" /Fo`"$portableBuild\\`" /Fe`"$portableBuild\portable_packer.exe`" /link cabinet.lib"
    $cmd += " && `"$portableBuild\portable_packer.exe`" `"$portableBuild\portable_stub.exe`" `"$stageDir`" `"$RepoRoot\dist\OpenAMK.exe`""
}

$env:PATH = "$QtPrefix\bin;$env:PATH"
cmd /c $cmd
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
Write-Host "Build succeeded: $BuildDir\OpenAMK.exe" -ForegroundColor Green
if ($Package -and -not (Test-Path "$RepoRoot\dist\OpenAMK.exe")) { throw "Portable executable missing" }
if ($Package -and (Test-Path "$RepoRoot\dist\OpenAMK.exe")) {
    $mb = [math]::Round((Get-Item "$RepoRoot\dist\OpenAMK.exe").Length / 1MB, 2)
    Write-Host "Single-file portable EXE: $RepoRoot\dist\OpenAMK.exe ($mb MB)" -ForegroundColor Cyan
}
