# PluginCheq — Dependencias y Toolchain (`DEPENDENCIES.md`)

| Componente | Versión / Fuente | Licencia | Rol en el Proyecto |
| :--- | :--- | :--- | :--- |
| **C++ Standard** | C++20 (`/std:c++20`, `/permissive-`, `/utf-8`) | Estándar ISO | Lenguaje base de DSP, backend y GUI. |
| **MSVC / Visual Studio BuildTools** | VS 2022 (`MSVC 14.44.35207` x64 + WinSDK `10.0.26100.0`) | Propietaria MS | Compilador nativo Windows 11 x64. |
| **CMake** | `>= 3.24` (`4.4.4` detectado en host) | BSD-3-Clause | Sistema de generación de proyectos y tests. |
| **JUCE Framework** | `8.0.4` (`juce-framework/JUCE`, vía CMake `FetchContent`) | GPLv3 / Comercial JUCE 8 | Wrapper VST3, gestión de parámetros APVTS y gráficos vectoriales 2D. |
| **Catch2** | `3.7.1` (`catchorg/Catch2`, solo en targets de test) | BSL-1.0 | Framework de pruebas unitarias, matemáticas DSP y ciclo de vida. |
| **Tracktion `pluginval`** | Release x64 Windows (`D:\Plugins\_Shared\Tools\pluginval\`) | GPLv3 (herramienta externa de QA) | Validador headless externo de cumplimiento VST3 (no enlazado al binario). |

## Notas de Aislamiento
- La librería estática `dsp_core` **no depende de JUCE** ni de APIs del sistema operativo; solo utiliza la biblioteca estándar C++20 (`<cmath>`, `<complex>`, `<vector>`, `<atomic>`, `<algorithm>`).
- No se enlazan librerías FFT de terceros (FFTW/IPP/PFFFT); `FftEngine` implementa Radix-2 Cooley-Tukey propio en doble precisión.
