# PluginCheq — Resultados de Pruebas y Auditoría Técnica Independiente (`TEST_RESULTS.md`)

- **ID de Auditoría:** `QA-01` (Auditoría Inicial) -> **`QA-02` (Re-Verificación de Cierre)**
- **Rol Auditor:** `qa-auditor` (Auditor Independiente de Calidad y Seguridad Técnica — sin modificaciones en `src/`, `CMakeLists.txt` ni `scripts/`)
- **Fecha de Ejecución:** 2026-11-30
- **Plataforma Verificada:** Windows x64, MSVC 19.44 (`Visual Studio 17 2022`, `Release`), C++20, JUCE `8.0.4`, Catch2 `v3.7.1`
- **Estado Global (`QA-02`):** **`VERIFIED` (Automatizado)** — `0` hallazgos `CRITICAL`, `0` hallazgos `HIGH` abiertos. Todos los hallazgos bloqueantes (`F01`, `F02`, `F03`, `F04`, `F05`, `F07`, `F09`) fueron corregidos por ingeniería y verificados empírica y visualmente. Validación interactiva en host real declarada explícitamente como **no confirmado en DAW**.

---

## 1. Comandos Exactos Ejecutados y Resultados (`QA-02`)

### 1.1 Compilación (`scripts\build.bat`)
- **Comando ejecutado:**
  ```bat
  cmd /c "cd /d C:\Users\tomas\.gemini\antigravity\scratch\dsp-analysis-toolkit && scripts\build.bat"
  ```
- **Resultado:** `EXIT CODE 0` — Compilación limpia de `dsp_core.lib`, `PluginCheq.vst3`, `dsp_tests.exe` y `plugin_tests.exe`.

### 1.2 Ejecución End-to-End de la Suite Oficial (`scripts\test.bat`)
- **Comando ejecutado:**
  ```bat
  cmd /c "cd /d C:\Users\tomas\.gemini\antigravity\scratch\dsp-analysis-toolkit && scripts\test.bat"
  ```
- **Resultado:** `EXIT CODE 0` (**100% APROBADO** de principio a fin).
- **Salida literal:**
  ```text
  ==> [PluginCheq QA] 1/3 Ejecutando pruebas matematicas y RT [dsp_tests]...
  Randomness seeded to: 3033499345
  ===============================================================================
  All tests passed (272615 assertions in 14 test cases)

  ==> [PluginCheq QA] 2/3 Ejecutando pruebas de ciclo de vida VST3 y snapshots PNG offscreen [plugin_tests]...
  Randomness seeded to: 474599566
  ===============================================================================
  All tests passed (6200 assertions in 4 test cases)

  ==> [PluginCheq QA] Todas las verificaciones automatizadas aprobaron.
  ```

### 1.3 Resumen de Binarios y Cobertura
| Componente de Prueba | Casos de Prueba (`TEST_CASE`) | Aserciones Ejecutadas | Estado |
| :--- | :---: | :---: | :---: |
| `dsp_tests.exe` (vía `scripts\test.bat`) | `14` | `272,615` | **PASS** (`VERIFIED` Automatizado) |
| `plugin_tests.exe` (vía `scripts\test.bat`) | `4` | `6,200` | **PASS** (`VERIFIED` Automatizado) |
| `pluginval.exe` (`D:\Plugins\_Shared\Tools\pluginval\pluginval.exe`) | N/A | N/A | **UNVERIFIED** (Binario no instalado en esta estación) |

---

## 2. Verificación Real-Time, Precisión Matemática y Recuperación `NaN`/`Inf`

1. **Cero Asignaciones Dinámicas y Cero Bloqueos en `processBlock` (`PluginRT`):**
   - Trampa global C++20 sobre `operator new`, `operator new[]`, `std::nothrow` y `std::align_val_t` (`alignas(64)`) activa alrededor de `DSPAnalysisProcessor::processBlock` en `{44.1k, 48k, 96k, 192k}` Hz, bloques `{1, 63, 512, 4512, 16384}`, modos `{0, 1, 2}`, bloque sobredimensionado `16,384` tras `prepareToPlay(48000, 512)` y ráfagas `NaN`/`Inf`/subnormales.
   - **Resultado:** **`gAudioAllocCount == 0`**. Además, `AnalysisWorker` eliminó por completo `juce::WaitableEvent` (`std::mutex`) y `juce::SpinLock`, sustituyéndolos por variables `std::atomic` verificadas en tiempo de compilación con `static_assert(is_always_lock_free)`.
2. **Passthrough Bit-Accurate IEEE-754:**
   - Comparación muestra a muestra (`==` y `std::bit_cast<std::uint32_t>`, incluyendo preservación de `-0.0f`) en canales `0` y `1`.
   - **Resultado:** **`bitMismatchCount == 0`**.
3. **Sanitización y Recuperación Automática tras Tormenta `NaN` / `±Inf` / `±1e-40f`:**
   - Tras inyectar 12 bloques con `quiet_NaN()`, `+Inf`, `-Inf` y `±1e-40f`, se inyectaron 24 bloques limpios de senoidal `1 kHz` **sin invocar `Reset`**.
   - **Resultado:** El 100% de los `2,049` bines (`magnitudeDb`, `phaseWrappedDeg`, `coherence`), `crestInDb`/`crestOutDb` y `thdPlusNoisePercent` (`< 0.2%`) convergen automáticamente a valores finitos exactos.
4. **Exactitud de `THD` y `THD+N` (`HarmonicEngine`):**
   - En `DynamicsHarmonicTests.cpp`: senoidal pura de `1 kHz` verifica `thdPercent < 0.01%` y `thdPlusNoisePercent < 0.05%`; senoidal `1 kHz` + `10% H2` verifica `thdPercent = 10.0 ± 0.5%` y `thdPlusNoisePercent = 10.0 ± 0.5%`.
   - En `06_harmonics_1280x800.png` (valor analítico exacto `6.8514%`): el motor reporta **`THD: 6.851% (-23.3 dB)`** y **`THD+N: 6.851% (-23.3 dB)`** (error `< 0.001%`).
5. **Bloqueo End-to-End de `Hold Trigger` (`DynamicsEngine`):**
   - Verificado en `DynamicsHarmonicTests.cpp`: con `setHoldTrigger(true)`, ráfagas transitorias posteriores no sobrescriben `attackTimeMs` ni `maxGrDb` hasta invocar `armRetrigger()`.

---

## 3. Auditoría Visual Offscreen (`QA-02` — 8 Capturas PNG en `build-vst3\ui_snapshots\`)

| # | Archivo (`build-vst3\ui_snapshots\`) | Resolución | Estado `QA-02` | Verificación Visual Píxel a Píxel |
| :---: | :--- | :---: | :---: | :--- |
| 1 | `01_linear_split_1280x800.png` | `1280x800` | **APROBADO** | 3 paneles (`Magnitude`, `Phase Wrapped`, `Coherence`), pestaña `[ Linear / EQ ]` activa, toggles `[ A ]`/`[ B ]` apagados por defecto, coherencia Smaart `< 40%` en gris punteado, retardo `0.25 ms (12.0 spl)` en verde y cero solapamientos. |
| 2 | `02_linear_inline_1280x800.png` | `1280x800` | **APROBADO** | 2 paneles maximizados (`Coh: In-Line`), etiquetas de frecuencia limpias al pie de `Phase` y trazas ponderadas por coherencia nítidas. |
| 3 | `03_linear_overlay_1280x800.png` | `1280x800` | **APROBADO** | Coherencia superpuesta en `Magnitude` con escala derecha `0.25 .. 1.00` perfectamente contenida en el margen derecho. |
| 4 | `04_dynamics_ramp_1280x800.png` | `1280x800` | **APROBADO** | Pestaña superior `[ Dynamics ]` y sub-pestaña `[ Ramp (I/O) ]` correctamente iluminadas; curva estática con `THR: -17.3 dBFS`, `RATIO: 4.0:1`, `MAKEUP: +4.0 dB` y punto de codo exactos. |
| 5 | `05_dynamics_atk_rel_1280x800.png` | `1280x800` | **APROBADO** | Pestaña `[ Dynamics ]` iluminada, retardo limpio `0.00 ms (0.0 spl)` (sin `-0.00 ms`), pastilla `ONSET 0 ms` dibujada en primer plano sin ser atravesada por la línea vertical de `ATK`, y lecturas `ATK: 18.5 ms`, `REL: 74.9 ms`, `MAX GR: -9.5 dB` + `CREST` nítidas. |
| 6 | `06_harmonics_1280x800.png` | `1280x800` | **APROBADO** | Pestaña `[ Harmonics / THD ]` iluminada, `f0: 1000 Hz (-6.0 dB)` redondeado limpio, `THD: 6.851% (-23.3 dB)`, `THD+N: 6.851% (-23.3 dB)` matemáticamente exacto y marcadores vacíos `H6..H8` en piso `-140 dB` suprimidos. |
| 7 | `07_advanced_drawer_1280x800.png` | `1280x800` | **APROBADO** | Cajón `Advanced` desplegado con encabezados `ANALYSIS ENGINE`, `DISPLAY SCALING` y `TIME ALIGNMENT` alineados sin colisiones. |
| 8 | `08_min_size_1240x620.png` | `1240x620` | **APROBADO** | Resolución mínima `1240x620` con cajón `Advanced` abierto: todos los controles, medidores, ejes y paneles son 100% legibles y libres de recortes. |

---

## 4. Estado de Cierre de Hallazgos (`QA-01` -> `QA-02`)

### Hallazgos Cerrados y Verificados (`CLOSED — VERIFIED`)
- **[F01 — `HIGH` -> CERRADO]** `scripts/test.bat:17-36`: Bloques condicionales reescritos sin paréntesis anidados. `scripts\test.bat` ejecuta `dsp_tests.exe` y `plugin_tests.exe` con `EXIT CODE 0`.
- **[F02 — `HIGH` -> CERRADO]** `src/dsp/HarmonicEngine.h:63-221`: Ventana Blackman-Harris de 7 términos periódica (`/ N`), normalización exacta por `enbwBins_`, integración de potencia en lóbulo principal `[peakBin - 7 .. peakBin + 7]` y bandas armónicas `[hBin - 5 .. hBin + 5]`. Verificado analítica y visualmente (`THD+N = 6.851%` vs `6.8514%` teórico).
- **[F03 — `HIGH` -> CERRADO]** `src/plugin/AnalysisWorker.h/.cpp` y `src/plugin/PluginProcessor.cpp`: Eliminados `juce::WaitableEvent` (`std::mutex`) y `juce::SpinLock`; comunicación 100% lock-free mediante `RingBuffer` SPSC y `std::atomic` (`is_always_lock_free`), más procesamiento por tramos `chunkCap` y punteros atómicos cacheados en `PluginProcessor`.
- **[F04 — `HIGH` -> CERRADO]** `src/plugin/PluginProcessor.cpp`, `src/plugin/AnalysisWorker.cpp`, `src/dsp/TransferFunctionEngine.cpp`, `src/dsp/DynamicsEngine.h`, `src/dsp/HarmonicEngine.h`: Sanitización `std::isfinite` + corte subnormal/overflow en frontera de entrada, worker y acumuladores espectrales/envolventes. Recuperación automática verificada por prueba automatizada.
- **[F05 — `MEDIUM` -> CERRADO]** `src/dsp/InterPluginBus.h:39-134`: `slot.name` inmutable inicializado en constructor (`"Bus 1".."Bus 8"`) y eliminado el reseteo cruzado de `readIdx` en `registerSender()`, preservando propiedad estricta SPSC y recuperación ante desfase `available > kRingCapacity`.
- **[F07 — `MEDIUM` -> CERRADO]** `src/dsp/DynamicsEngine.h`, `src/plugin/AnalysisWorker.*`, `src/ui/DynamicsPlotComponent.h`, `src/ui/PluginEditor.cpp`: `Hold Trigger` conectado de extremo a extremo con buffers de *staging* (`stageInDb_`/`stageOutDb_`/`stageGrDb_`).
- **[F09 — `LOW` -> CERRADO]** `src/ui/*`: Sincronización de pestañas en `setViewForTesting`, redondeo entero `f0: 1000 Hz`, supresión de pines armónicos bajo `-135 dB`, corrección de `-0.00 ms`, orden Z en dos pasadas para `ONSET 0 ms` y estado inicial apagado de `[ A ]` / `[ B ]` verificados en las 8 capturas PNG.

### Observaciones Menores Remanentes (No Bloqueantes — `MEDIUM` / `LOW` Backlog)
1. **[F06-Parcial — `MEDIUM`]** `src/dsp/SpectrumSmoothing.cpp:35-63` y `src/dsp/WindowFunctions.cpp:22`:
   - `HarmonicEngine.h` ya utiliza ventana periódica (`/ N`), pero `WindowFunctions::generate` mantiene denominador `size - 1` (ventana simétrica) y `SpectrumSmoothing::apply` promedia valores en dB alojando un `std::vector<double> prefix(n + 1)` temporal en el hilo worker (no afecta al hilo de audio RT).
2. **[F08 — `LOW/MEDIUM`]** `src/ui/*` métodos `paint()`:
   - Las rutas `juce::Path` están pre-reservadas, pero la construcción de etiquetas `juce::String` temporales en `paint()` realiza pequeñas asignaciones en el hilo GUI a 30 Hz (cero impacto en el hilo de audio RT).
3. **[Doc/Parámetro — `LOW`]** `src/plugin/Parameters.h:61` vs `docs/SIGNAL_FLOW.md:14`:
   - `InterPluginBus` soporta 8 canales (`Bus 1..8`), mientras el selector `tapChannel` expone 4 (`Bus 1..4`); asimismo, si el usuario asigna manualmente dos instancias `Tap Sender` al mismo número de bus, ambas escribirán sobre dicho slot.

---

## 5. Matriz Final de Verificación (`QA-02`)

| Dominio | Estado | Evidencia |
| :--- | :---: | :--- |
| Motores Matemáticos DSP (`TransferFunction`, `DelayFinder`, `Dynamics`, `Harmonics THD & THD+N`) | **`VERIFIED` (Automatizado)** | `dsp_tests.exe` (`14` test cases, `272,615` assertions). |
| Seguridad Real-Time (`0` allocs, `0` mutexes/locks, Passthrough Bit-Accurate, Recuperación `NaN`/`Inf`) | **`VERIFIED` (Automatizado)** | `plugin_tests.exe` (`4` test cases, `6,200` assertions) + auditoría estática `QA-02`. |
| Integridad Visual, Tipografía UTF-8 y Layout Responsivo (`1280x800` y `1240x620`) | **`VERIFIED` (Automatizado)** | Inspección visual de las 8 capturas PNG en `build-vst3\ui_snapshots\`. |
| Orquestación `scripts\build.bat` + `scripts\test.bat` | **`VERIFIED` (Automatizado)** | Ambos scripts finalizan con `EXIT CODE 0`. |
| Validación Externa `pluginval` (Strictness 5) | **no confirmado en DAW / Host** | `pluginval.exe` no instalado localmente en `D:\Plugins\_Shared\Tools\pluginval\`. |
| Validación en Sesión Real de DAW (Ableton Live 12 / Reaper, ASIO/MME, DPI `1.5x`) | **no confirmado en DAW** | Pendiente de prueba interactiva final por el usuario en DAW real. |
