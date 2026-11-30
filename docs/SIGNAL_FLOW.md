# PluginCheq — Flujo de Señal y Concurrencia (`SIGNAL_FLOW.md`)

Diagrama y contrato de transporte de audio y telemetría desde los buses VST3 del host hasta el renderizado de interfaz.

---

## 1. Camino de Audio en Tiempo Real (`DSPAnalysisProcessor::processBlock`)

1. **Entrada Principal (`Bus 0` — Stereo Main In/Out):**
   - `PluginCheq` opera en **passthrough bit-accurate**: las muestras del bus principal no sufren ganancia, filtrado, suma ni generación interna.
2. ** Selección de Par de Medición (`REF` vs `MEAS`):**
   - **Modo 0 — `Sidechain -> Main`:** `REF` = mezcla mono (o canal seleccionado L/R/Mid/Side) del `Bus 1 (Sidechain)`; `MEAS` = `Bus 0 (Main)`.
   - **Modo 1 — `Tap Receiver (Bus -> Main)`:** `REF` leído sin bloqueos desde `InterPluginBus` (instancia `Tap Sender` colocada antes de la cadena de plugins bajo prueba); `MEAS` = `Bus 0 (Main)`.
   - **Modo 2 — `Tap Sender`:** Publica el bus principal en el slot seleccionado (`Ch 1..8`) de `InterPluginBus` y deja pasar el audio intacto.
3. **Empuje Lock-Free hacia Análisis:**
   - Conversión `float -> double` sobre buffers pre-asignados en constructor (`scratchMain_`, `scratchSidechain_`, `tapFloatScratch_` de `16,384` muestras; cero `resize` en tiempo real).
   - Escritura atómica SPSC hacia `refRing_` y `measRing_` (`capacidad = 262,144` muestras por anillo, suficiente para absorber ráfagas de host de hasta `20,000` muestras sin realocar).

---

## 2. Hilo de Trabajo (`AnalysisWorker::workerLoop`)

```text
refRing_ / measRing_ (SPSC, 262k double)
        │
        ▼  pop(hop = fftSize / 4) -> hopScratchRef_ / hopScratchMeas_
        ├──► [Flujo Cronológico 1:1 sin solapamiento] ──► DynamicsEngine::processBlock(hop)
        │                                                    ├─ Curva Ramp (-60..0 dBFS) + Makeup Offset
        │                                                    ├─ Scope 600 ms @ 1 ms + Trigger Attack/Release
        │                                                    └─ Crest Factor (In / Out / Delta dB)
        │
        └──► [Ventana Deslizante 75% Overlap (fftSize)] ─► TransferFunctionEngine::processBlock(fftSize)
                                                             ├─ FFT Radix-2 + Sxx, Syy, Sxy + Coherencia
                                                             ├─ DelayFinder GCC-PHAT + Compensación de Fase
                                                             ├─ Suavizado 1/24 .. 1/1 Octava
                                                             └─► HarmonicEngine::processBlock(meas, fftSize)
```

- **Seguridad ante `prepareToPlay` repetidos del Host:** `AnalysisWorker::prepare()` detiene limpiamente el hilo worker antes de tocar capacidades de `refRing_`/`measRing_`, y difiere toda preparación de motores internos (`engine_`, `dynamicsEngine_`, `harmonicEngine_`) al propio hilo worker mediante `applyPendingConfig()`.

---

## 3. Transporte a Interfaz (`TripleBuffer<TransferFunctionFrame>`)

- `AnalysisWorker` escribe el cuadro completo en el buffer trasero de `TripleBuffer` y publica con intercambio atómico `acq_rel`.
- `PluginEditor::timerCallback()` (`30 Hz`) consume el último cuadro disponible (salvo que `Freeze` esté activo) y actualiza `TransferPlotComponent`, `DynamicsPlotComponent` y `HarmonicPlotComponent`.
- Todos los métodos `paint()` operan sin asignaciones dinámicas en heap.
