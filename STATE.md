# PluginCheq — Estado Actual del Proyecto (`STATE.md`)

**Última actualización:** 2026-11-30  
**Ubicación canónica:** `D:\Plugins\VSTQ\PluginCheq`  
**Remoto Git:** `https://github.com/midiqq/PluginCheq.git` (`main`)

## Resumen de Módulos y Estados

| Módulo / Funcionalidad | Estado | Evidencia / Notas |
| :--- | :--- | :--- |
| **Passthrough Bit-Accurate y Eliminación de Generador Interno** | `VERIFIED` (Automatizado) / *No confirmado en DAW tras últimos commits* | `SignalGenerator` eliminado; restauración XML heredada probada en `plugin_tests`. |
| **Motor Lineal Dual-Channel ($H_1$, Fase, Coherencia $\gamma^2$, GCC-PHAT)** | `VERIFIED` (Automatizado) | `TransferFunctionTests` + `Phase2Tests` (`dsp_tests`). |
| **Paso Funcional 1 — Coherencia estilo Smaart (`Blank %` + `Split / In-Line / Overlay`)** | `VERIFIED` (Automatizado) / *Pendiente validación visual en DAW* | `ParamID::coherenceMode`, `ParamID::coherenceThreshold` (0–90%, def. 40%), traza en 4 bandas sin allocaciones en `paint()`. |
| **Paso Funcional 2 — `Dynamics` (`Ramp` con `Auto-Null Makeup` + `Attack/Release` 600 ms @ 1 ms + `GR` + `Crest`)** | `VERIFIED` (Automatizado) / *Pendiente validación en DAW* | Captura automática de escalón, cursores 63.2% `ATK`/`REL` en ms, `Crest` en esquina inferior derecha (`DynamicsHarmonicTests`). |
| **Estabilidad Ableton Live 12 (`4512` muestras MME/DX y concurrencia GUI)** | `VERIFIED` (Automatizado) / *Pendiente confirmación final del usuario en Ableton* | `RingBuffer` de `262,144` muestras; `prepare()` detiene worker antes de redimensionar; `PluginLifecycleTests`. |
| **Paso Funcional 3 — Vista `Hammerstein` (`H1..H5` vs frecuencia en barrido)** | `PROPOSED` (En Fase de Especificación) | Esperando definición del usuario sobre ubicación (`1A` vs `1B`), escala (`dBc`/`dBFS`) y controles de limpieza/filtros. |
| **Paso 4 — Migración Estética Incremental (Teenage Engineering)** | `PROPOSED` (En espera) | Bloqueado deliberadamente hasta completar y verificar el Paso Funcional 3. |
| **Histéresis Up/Down en `Dynamics -> Ramp`** | `PROPOSED` (Backlog — "al pendiente") | Solo se evaluará si puede integrarse sin recargar visualmente la pantalla. |

## Bloqueos y Riesgos Activos
- **Validación acústica y visual en host nativo (Ableton Live 12 / Reaper):** Antigravity no controla aplicaciones de escritorio Win32 ni escucha audio; requiere prueba manual breve del usuario tras ejecutar `dist\INSTALAR_VST3.bat`.
