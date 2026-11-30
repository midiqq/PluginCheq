@echo off
setlocal
cd /d "%~dp0\.."

set "DSP_TESTS=build-vst3\Release\dsp_tests.exe"
if not exist "%DSP_TESTS%" set "DSP_TESTS=build-vst3\tests\Release\dsp_tests.exe"

if not exist "%DSP_TESTS%" (
    echo [ERROR] No existe %DSP_TESTS%. Ejecuta scripts\build.bat primero.
    exit /b 1
)

echo ==^> [PluginCheq QA] 1/3 Ejecutando pruebas matematicas y RT [dsp_tests]...
"%DSP_TESTS%" %*
if errorlevel 1 exit /b 1

set "PLUGIN_TESTS=build-vst3\Release\plugin_tests.exe"
if not exist "%PLUGIN_TESTS%" goto check_pluginval
echo ==^> [PluginCheq QA] 2/3 Ejecutando pruebas de ciclo de vida VST3 y snapshots PNG offscreen [plugin_tests]...
"%PLUGIN_TESTS%" %*
if errorlevel 1 exit /b 1

:check_pluginval
if not "%~1"=="" goto done
set "PLUGINVAL=D:\Plugins\_Shared\Tools\pluginval\pluginval.exe"
set "VST3_BUNDLE=build-vst3\PluginCheq_artefacts\Release\VST3\PluginCheq.vst3"
if not exist "%PLUGINVAL%" goto done
if not exist "%VST3_BUNDLE%" goto done

echo ==^> [PluginCheq QA] 3/3 Ejecutando validacion de host VST3 con pluginval [strictness 5]...
"%PLUGINVAL%" --strictness-level 5 --validate-in-process --skip-gui-tests "%VST3_BUNDLE%"
if errorlevel 1 exit /b 1

:done
echo ==^> [PluginCheq QA] Todas las verificaciones automatizadas aprobaron.
exit /b 0
