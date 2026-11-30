# Changelog — PluginCheq

Todos los cambios relevantes del proyecto se documentan en este archivo siguiendo estados verificables.

## [Unreleased — 0.2.0-dev] — 2026-11-30

### Gobernanza, Arquitectura y QA
- Adoptado el protocolo **Master Agent** dentro de `D:\Plugins\VSTQ\PluginCheq` con separación estricta de roles (`dsp-engineer`, `audio-backend-engineer`, `gui-engineer`, `qa-auditor` independiente).
- Creados `AGENTS.md` raíz, `STATE.md`, `DECISIONS.md` y la suite documental técnica (`DSP_DESIGN.md`, `SIGNAL_FLOW.md`, `TEST_PLAN.md`, `TEST_RESULTS.md`, `DEPENDENCIES.md`, `KNOWN_ISSUES.md`).
- Reescritos `scripts\build.bat`, `scripts\test.bat` y `scripts\package.bat` en Batch nativo (sin requerir `-ExecutionPolicy Bypass`), integrando ejecución automática de `pluginval` y exportación de capturas PNG offscreen de UI.
- Retirado el binario compilado `dist/PluginCheq.vst3` del seguimiento de Git (`.gitignore`), preservando su generación local mediante `scripts\package.bat`.

### Añadido (Funcionalidades Verificadas Automatizadamente)
- **Paso Funcional 2 — `Dynamics` Dual-Mode (`2bf27a5`):**
  - Sub-selector `[ Ramp (I/O) | Attack / Release ]` en `DynamicsPlotComponent`.
  - Toggle `Auto-Null Makeup` en `Ramp (I/O)` para descontar ganancia lineal pre-umbral sobre la diagonal `1:1`.
  - Scope `Attack / Release` de `600 ms` @ `1 ms` con traza superpuesta de `Gain Reduction (dB)`, disparo automático de escalón (`Hold Trigger` / `Re-Trigger`) y cursores verticales automáticos de `63.2%` (`Attack ms` y `Release ms`).
  - Telemetría discreta de `Crest Factor` (`In -> Out [Delta dB]`) en esquina inferior derecha con constantes de tiempo igualadas.
- **Paso Funcional 1 — Coherencia estilo Smaart (`dc8eb10`):**
  - Control `Blank: 0%–90%` (defecto `40%`) que desatura progresivamente las curvas de Magnitud y Fase y las vuelve punteadas/translúcidas debajo del umbral de coherencia.
  - Selector `Coh: Split` (3 paneles) | `Coh: In-Line` (2 paneles maximizados) | `Coh: Overlay` (coherencia superpuesta sobre Magnitud).

### Corregido
- **Crash en Ableton Live 12.4.16 (`a5fca76`):** Ampliada la capacidad de `RingBuffer` a `262,144` muestras, parada segura del hilo worker antes de re-preparar buffers (`4512` muestras MME/DirectX) y preparación de motores trasladada al hilo `AnalysisWorker`.
- **Restauración y codificación de UI (`d0c8442`):** Revertida la reescritura fallida `8e04cdd` a la base funcional estable, eliminados todos los caracteres corruptos UTF-8 (`â□□`) y alineados dinámicamente los encabezados del panel `Advanced`.
- **Pureza de Señal:** Eliminado por completo el generador de señales interno (`SignalGenerator.h`) para garantizar passthrough 100% bit-accurate.
