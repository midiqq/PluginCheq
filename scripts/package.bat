@echo off
setlocal
cd /d "%~dp0\.."

set "SRC_VST3=build-vst3\PluginCheq_artefacts\Release\VST3\PluginCheq.vst3"
set "DIST_DIR=dist"
set "DIST_VST3=dist\PluginCheq.vst3"

if not exist "%SRC_VST3%" (
    echo [ERROR] No existe %SRC_VST3%. Ejecuta scripts\build.bat primero.
    exit /b 1
)

echo ==^> [PluginCheq Package] Sincronizando bundle VST3 hacia %DIST_VST3%...
robocopy "%SRC_VST3%" "%DIST_VST3%" /MIR /NFL /NDL /NJH /NJS /NP >nul
if errorlevel 8 (
    echo [ERROR] Fallo robocopy al empaquetar el bundle VST3.
    exit /b 1
)

if exist "docs\MANUAL_DE_USUARIO.md" (
    copy /Y "docs\MANUAL_DE_USUARIO.md" "%DIST_DIR%\MANUAL_DE_USUARIO.md" >nul
)

echo ==^> [PluginCheq Package] Paquete listo en dist\PluginCheq.vst3.
exit /b 0
