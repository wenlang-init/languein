[CmdletBinding()]
param(
    [string]$BuildDir = "build\ucrt64",
    [ValidateSet("Debug", "Release", "RelWithDebInfo", "MinSizeRel")]
    [string]$BuildType = "Release",
    [switch]$Clean,
    [switch]$RunTests
)

$ErrorActionPreference = "Stop"
$ucrt = "C:\msys64\ucrt64"
$gcc = Join-Path $ucrt "bin\gcc.exe"
$cmake = Join-Path $ucrt "bin\cmake.exe"
$ctest = Join-Path $ucrt "bin\ctest.exe"
$ninja = Join-Path $ucrt "bin\ninja.exe"
$root = Split-Path -Parent $PSScriptRoot

foreach ($tool in @($gcc, $cmake, $ctest, $ninja)) {
    if (-not (Test-Path -LiteralPath $tool)) {
        throw "UCRT64 tool not found: $tool"
    }
}

$env:PATH = (Join-Path $ucrt "bin") + ";" + $env:PATH
Push-Location $root
try {
    if ([System.IO.Path]::IsPathRooted($BuildDir)) {
        $buildFull = [System.IO.Path]::GetFullPath($BuildDir)
    } else {
        $buildFull = [System.IO.Path]::GetFullPath((Join-Path $root $BuildDir))
    }
    if ($Clean -and (Test-Path -LiteralPath $buildFull)) {
        $allowedRoot = [System.IO.Path]::GetFullPath((Join-Path $root "build")) + [System.IO.Path]::DirectorySeparatorChar
        if (-not ($buildFull + [System.IO.Path]::DirectorySeparatorChar).StartsWith($allowedRoot, [System.StringComparison]::OrdinalIgnoreCase)) {
            throw "For safety, -Clean only removes directories under the project's build folder."
        }
        Remove-Item -LiteralPath $buildFull -Recurse -Force
    }
    & $cmake -S $root -B $buildFull -G Ninja "-DCMAKE_BUILD_TYPE=$BuildType" `
        "-DCMAKE_C_COMPILER=$gcc" "-DCMAKE_MAKE_PROGRAM=$ninja" "-DPINYIN9_BUILD_TESTS=ON"
    if ($LASTEXITCODE -ne 0) { throw "CMake configure failed with exit code $LASTEXITCODE" }
    & $cmake --build $buildFull --parallel
    if ($LASTEXITCODE -ne 0) { throw "Build failed with exit code $LASTEXITCODE" }
    Write-Host "Built pinyin9 with UCRT64 in $buildFull"
    if ($RunTests) {
        & $ctest --test-dir $buildFull --output-on-failure
        if ($LASTEXITCODE -ne 0) { throw "CTest failed with exit code $LASTEXITCODE" }
    }
} finally {
    Pop-Location
}
