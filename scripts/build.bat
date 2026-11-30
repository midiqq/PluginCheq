@echo off
setlocal EnableDelayedExpansion
cd /d "%~dp0\.."

set "CONFIG=Release"
if not "%~1"=="" set "CONFIG=%~1"

echo ==^> [PluginCheq Build] Configurando CMake (%CONFIG%)...
if not exist "build-vst3\CMakeCache.txt" (
    cmake -B build-vst3 -G "Visual Studio 17 2022" -A x64
    if errorlevel 1 exit /b 1
)

REM Sincronizar timestamps de unidades .cpp propias para garantizar consistencia ABI ante cambios en headers .h
for /r "src" %%F in (*.cpp) do copy /b "%%F"+,, "%%F" >nul 2>&1
for /r "tests" %%F in (*.cpp) do copy /b "%%F"+,, "%%F" >nul 2>&1

echo ==^> [PluginCheq Build] Compilando VST3 y suites de verificacion...
cmake --build build-vst3 --config %CONFIG%
if errorlevel 1 (
    echo [ERROR] Fallo la compilacion CMake/MSBuild.
    exit /b 1
)

echo ==^> [PluginCheq Build] Compilacion finalizada con exito.
exit /b 0
