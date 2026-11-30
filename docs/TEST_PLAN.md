# PluginCheq — Plan de Pruebas y Criterios de Validación (`TEST_PLAN.md`)

Matriz de verificación diseñada para demostrar corrección matemática DSP, seguridad en tiempo real, estabilidad de ciclo de vida VST3 e integridad visual antes de validar en DAW.

---

## Capa 1 — Pruebas Unitarias y de Referencia Matemática (`dsp_tests`)
1. **Identidad y Linealidad (`TransferFunctionTests`):**
   - Señal idéntica `REF == MEAS`: magnitud `0.0 dB` ($\pm 0.05\text{ dB}$), fase `0.0 deg` ($\pm 0.5^\circ$), coherencia $\gamma^2 > 0.999$.
   - Atenuación/ganancia exacta (`-6 dB`, `+12 dB`) e inversión de polaridad (`180 deg`).
   - Filtro Butterworth pasa-bajos de 2do orden @ `1 kHz`: caída `-3.01 dB` en `1 kHz` y pendiente `-12 dB/oct`.
2. **Retardo y Compensación (`Phase2Tests`):**
   - Retardo entero y fraccional sub-muestra conocido: error de `DelayFinder` GCC-PHAT $< 0.1$ muestras; fase compensada plana alrededor de `0 deg`.
   - Suavizado fraccional de octava conserva energía de banda plana sin sesgo DC/Nyquist.
3. **Dinámica y Balística (`DynamicsHarmonicTests`):**
   - Compresor `4:1` sobre `-12 dBFS` con `+4.0 dB` de Makeup Gain: detección de ratio, curva `Ramp` y `estimatedMakeupDb` ($\pm 0.8\text{ dB}$).
   - Escalón de tono (`-30 -> -4 -> -30 dBFS`) con compresor RC conocido ($\tau_{\text{atk}} = 20\text{ ms}$, $\tau_{\text{rel}} = 80\text{ ms}$, `GR = -9 dB`): disparo automático, `maxGrDb`, `attackTimeMs`, `releaseTimeMs`, `armRetrigger()` y `Crest Factor` estable.
4. **Distorsión Armónica (`DynamicsHarmonicTests`):**
   - Fundamental `1 kHz` @ `-6 dBFS` + `H2` (`2 kHz`) @ `-26 dBFS`: detección exacta de $f_0$, `H2 = -20 dBc` y `THD = 10%`.
5. **Primitivas Lock-Free (`RealTimeSafetyTests`):**
   - `RingBuffer` SPSC concurrente (`200,000` muestras exactas sin pérdidas ni corrupción) y `TripleBuffer` monotónico sin tearing (`50,000` cuadros).

---

## Capa 2 — Ciclo de Vida VST3, Tortura RT y Snapshots Visuales (`plugin_tests`)
1. **Secuencia de Arranque Ableton Live 12:**
   - Creación y `paint()` del editor *antes* de `prepareToPlay` (cuadros vacíos).
   - Restauración de estado XML heredado con parámetros eliminados (`generatorType`, `routingMode=3`).
   - Secuencia `prepareToPlay(48000, 512)` -> `processBlock` -> `prepareToPlay(48000, 4512)` -> `prepareToPlay(96000, 20000)` mientras corren audio y `paint()` concurrentes.
2. **Tortura de Seguridad Real-Time y Passthrough Bit-Accurate:**
   - Barrido de sample rates (`44.1k`, `48k`, `96k`, `192k`) y tamaños de bloque extremos (`1`, `63`, `512`, `4512`, `16384`).
   - Inyección de `NaN`, `Inf` y subnormales en entradas sin colapsar el worker ni corromper el audio principal.
   - Verificación muestra a muestra de passthrough bit-accurate (`Out == In` exacto) y conteo de `0` asignaciones de memoria en el hilo de audio durante `processBlock`.
3. **Interconexión Dual-Instance (`InterPluginBus`):**
   - Transmisión `TapSender -> PluginTapBus` entre dos instancias activas simultáneas.
4. **Auditoría Visual Offscreen Automática (`.png`):**
   - Exportación determinista de capturas PNG en `build-vst3/ui_snapshots/` cubriendo todas las vistas (`Linear Split/In-Line/Overlay`, `Dynamics Ramp/Attack-Release`, `Harmonics`, `Advanced Drawer`, `Help Overlay` y resolución mínima `1240x620`) para inspección visual por `qa-auditor`.

---

## Capa 3 — Validación de Host VST3 Headless (`pluginval`)
- Ejecución de `pluginval.exe --strictness-level 5 --validate-in-process` sobre `PluginCheq.vst3` verificando automatización, estados, buses y estabilidad multi-hilo.

---

## Capa 4 — Checklist Manual en DAW (Usuario Final — Ableton Live 12 / Reaper)
1. Ejecutar `dist\INSTALAR_VST3.bat` (limpia versiones viejas e instala el bundle nuevo).
2. Abrir Ableton Live 12.4.16 @ buffer `4512` (y ASIO si aplica) e insertar dos instancias (`Tap Sender` antes de un EQ/Compresor y `Tap Receiver` después).
3. Comprobar ausencia de coloración audible (null test), respuesta fluida de `Blank %` en `Linear`, captura `Attack/Release` en `Dynamics` y redimensionamiento de ventana en pantalla `1.5x` DPI.
