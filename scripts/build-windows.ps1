$ErrorActionPreference = "Stop"

$RootDir = Split-Path -Parent (Split-Path -Parent $MyInvocation.MyCommand.Path)
Set-Location $RootDir

if (-not (Test-Path "third_party/obs-studio-headers/libobs/obs-module.h")) {
    New-Item -ItemType Directory -Force -Path "third_party" | Out-Null
    git clone --depth 1 --filter=blob:none --sparse https://github.com/obsproject/obs-studio.git third_party/obs-studio-headers
    Push-Location third_party/obs-studio-headers
    git sparse-checkout set libobs
    Pop-Location
}

if (-not (Test-Path "third_party/onnxruntime/build/native/include/onnxruntime_cxx_api.h")) {
    Write-Host "Downloading ONNX Runtime DirectML (supports AMD RX 560)..."
    Invoke-WebRequest -Uri "https://www.nuget.org/api/v2/package/Microsoft.ML.OnnxRuntime.DirectML/1.19.2" -OutFile "ort-dml.zip"
    Expand-Archive -Path "ort-dml.zip" -DestinationPath "third_party/onnxruntime" -Force
    Remove-Item "ort-dml.zip" -Force
}

if (-not (Test-Path "third_party/libobs/lib/obs.lib")) {
    $ObsDll = "C:\Program Files\obs-studio\bin\64bit\obs.dll"
    if (-not (Test-Path $ObsDll)) {
        throw "Could not find $ObsDll. Please install OBS Studio 64-bit first or place obs.lib in third_party/libobs/lib/."
    }
    $vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
    $vsPath = & $vswhere -latest -property installationPath
    $vcvars = Join-Path $vsPath "VC\Auxiliary\Build\vcvars64.bat"
    cmd /c "`"$vcvars`" && dumpbin /EXPORTS `"$ObsDll`" > exports.txt"
    $lines = Get-Content exports.txt
    $def = @("LIBRARY obs", "EXPORTS")
    foreach ($line in $lines) {
        if ($line -match '^\s+\d+\s+[0-9A-Fa-f]+\s+[0-9A-Fa-f]+\s+(\S+)') {
            $def += "  $($Matches[1])"
        }
    }
    $def | Set-Content -Encoding ASCII obs.def
    New-Item -ItemType Directory -Force -Path "third_party/libobs/lib" | Out-Null
    cmd /c "`"$vcvars`" && lib /def:obs.def /out:third_party\libobs\lib\obs.lib /machine:x64"
    Remove-Item exports.txt, obs.def -Force
}

cmake -B build -G "Visual Studio 17 2022" -A x64 `
    -DOBS_LIB_DIR="$RootDir/third_party/libobs/lib" `
    -DONNXRUNTIME_DIR="$RootDir/third_party/onnxruntime"
cmake --build build --config Release
cmake --install build --config Release --prefix dist/obs-beauty-blur-windows-x64

Write-Host "Build complete! Output in: $RootDir\dist\obs-beauty-blur-windows-x64"
