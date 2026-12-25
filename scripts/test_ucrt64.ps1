[CmdletBinding()]
param(
    [string]$BuildDir = "build\ucrt64",
    [switch]$Benchmark,
    [switch]$SkipBuild
)

$ErrorActionPreference = "Stop"
$ucrt = "C:\msys64\ucrt64"
$root = Split-Path -Parent $PSScriptRoot
$env:PATH = (Join-Path $ucrt "bin") + ";" + $env:PATH
if ([System.IO.Path]::IsPathRooted($BuildDir)) {
    $buildFull = [System.IO.Path]::GetFullPath($BuildDir)
} else {
    $buildFull = [System.IO.Path]::GetFullPath((Join-Path $root $BuildDir))
}
if (-not $SkipBuild) {
    & (Join-Path $PSScriptRoot "build_ucrt64.ps1") -BuildDir $BuildDir
}
& (Join-Path $ucrt "bin\ctest.exe") --test-dir $buildFull --output-on-failure
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
& (Join-Path $buildFull "pinyin9_tests.exe")
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
& (Join-Path $buildFull "t26_tests.exe")
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
& (Join-Path $buildFull "hwr_tests.exe")
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
& (Join-Path $buildFull "asr_tests.exe")
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
& (Join-Path $buildFull "tts_tests.exe")
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
if ($Benchmark) {
    & (Join-Path $buildFull "pinyin9_bench.exe")
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    & (Join-Path $buildFull "t26_bench.exe")
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    & (Join-Path $buildFull "hwr_bench.exe")
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    & (Join-Path $buildFull "asr_bench.exe")
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
}
