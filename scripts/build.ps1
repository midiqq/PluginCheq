<#
.SYNOPSIS
    Compila el target de producción PluginCheq (VST3) y la suite de pruebas Catch2 en modo Release.
#>
[CmdletBinding()]
param (
    [string]$Config = "Release",
    [int]$Jobs = 0
)

$ErrorActionPreference = "Stop"
$RepoRoot = Split-Path -Parent (Split-Path -Parent $MyInvocation.MyCommand.Path)
Set-Location $RepoRoot

Write-Host "==> [PluginCheq Build] Configurando CMake en $Config..." -ForegroundColor Cyan
if (-not (Test-Path "$RepoRoot\build-vst3\CMakeCache.txt")) {
    cmake -B build-vst3 -G "Visual Studio 17 2022" -A x64
}

Write-Host "==> [PluginCheq Build] Compilando VST3 y Tests..." -ForegroundColor Cyan

# Ensure all project .cpp translation units recompile whenever any project .h is newer than existing .obj files
$LatestHeader = Get-ChildItem -Path "$RepoRoot\src", "$RepoRoot\tests" -Recurse -Filter "*.h" |
    Sort-Object LastWriteTimeUtc -Descending | Select-Object -First 1
$ObjDirs = @(
    "$RepoRoot\build-vst3\dsp_core.dir\$Config",
    "$RepoRoot\build-vst3\PluginCheq.dir\$Config",
    "$RepoRoot\build-vst3\dsp_tests.dir\$Config",
    "$RepoRoot\build-vst3\plugin_tests.dir\$Config"
) | Where-Object { Test-Path $_ }
if ($LatestHeader -and $ObjDirs.Count -gt 0) {
    $OldestObj = Get-ChildItem -Path $ObjDirs -Filter "*.obj" -ErrorAction SilentlyContinue |
        Sort-Object LastWriteTimeUtc | Select-Object -First 1
    if ($OldestObj -and $LatestHeader.LastWriteTimeUtc -gt $OldestObj.LastWriteTimeUtc) {
        $Now = Get-Date
        Get-ChildItem -Path "$RepoRoot\src", "$RepoRoot\tests" -Recurse -Filter "*.cpp" |
            ForEach-Object { $_.LastWriteTime = $Now }
    }
}

if ($Jobs -gt 1) {
    cmake --build build-vst3 --config $Config -j $Jobs
} else {
    cmake --build build-vst3 --config $Config
}
if ($LASTEXITCODE -ne 0) {
    throw "Error de compilación en CMake/MSBuild (exit code $LASTEXITCODE)."
}

Write-Host "==> [PluginCheq Build] Compilación finalizada con éxito." -ForegroundColor Green
