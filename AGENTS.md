# PluginCheq — Reglas del Proyecto y Constitución de Ingeniería

Este repositorio hereda el protocolo del workspace maestro (`../AGENTS.md` y `../MASTER_SYSTEM/`) y fija las reglas específicas e inquebrantables de **PluginCheq** (analizador científico DSP VST3 en tiempo real).

## 1. Propiedad Estricta de Directorios por Rol
- **Master Agent & Software Architect (Hilo Central):** Especificaciones, diseño de interfaces/contratos C++, integración Git, coordinación y aprobación final.
- **`dsp-engineer`:** Escritura exclusiva en `src/dsp/`. C++20 puro, cero dependencias de JUCE/GUI.
- **`audio-backend-engineer`:** Escritura exclusiva en `src/plugin/` y `CMakeLists.txt`. Procesador VST3, APVTS, hilos lock-free y estado XML.
- **`gui-engineer`:** Escritura exclusiva en `src/ui/`. Componentes JUCE, gráficos vectoriales y layout.
- **`qa-auditor` (Independiente):** **Prohibido modificar `src/`**. Escritura exclusiva en `tests/` y `docs/TEST_RESULTS.md`. El implementador nunca es el único validador.

## 2. Leyes de Audio en Tiempo Real (`processBlock`)
1. **Cero Asignaciones Dinámicas:** Prohibido `new`, `delete`, `malloc`, `free`, `std::vector::resize` o `push_back` en `DSPAnalysisProcessor::processBlock` y funciones alcanzables desde él.
2. **Cero Bloqueos:** Prohibido `std::mutex`, `juce::CriticalSection`, syscalls o I/O en el hilo de audio. Comunicación exclusivamente vía `dsp::RingBuffer` (SPSC) y `std::atomic`.
3. **Passthrough Bit-Accurate:** El bus principal de audio debe salir 100% idéntico a la entrada (cero coloración, cero generadores internos).
4. **Resiliencia de Host:** Soportar re-preparaciones dinámicas (`44.1 kHz – 192 kHz`, bloques de `1` a `20,000` muestras como Ableton Live MME/DirectX `4512`) y entradas con `NaN`/`Inf`/denormals.

## 3. Leyes de Interfaz Gráfica (`src/ui/`)
1. **Cero Asignaciones en `paint()`:** Pre-reservar buffers o usar primitivos en stack.
2. **Codificación Limpia (Cero Mojibake):** `juce::String(const char*)` interpreta bytes crudos como Latin-1. Usar ASCII puro de 7 bits para etiquetas técnicas en inglés, o `juce::String::fromUTF8(...)` explícito para español con tildes/símbolos.
3. **Verificación Visual Offscreen:** Ningún cambio visual se aprueba sin inspeccionar las capturas PNG offscreen generadas por `plugin_tests` en tamaño mínimo (`1240x620`) y estándar (`1280x800`), comprobando cero textos superpuestos y cero pérdida de controles.

## 4. Comandos Nativos de Compilación y Verificación (Sin eludir ExecutionPolicy)
- Compilar: `scripts\build.bat`
- Ejecutar suite DSP + Ciclo de Vida VST3 + Snapshots PNG + `pluginval` (si disponible): `scripts\test.bat`
- Empaquetar bundle local `dist\PluginCheq.vst3`: `scripts\package.bat`

## 5. Estados de Implementación
`PROPOSED` -> `IN_PROGRESS` -> `IMPLEMENTED` -> `TESTED` -> `VERIFIED` -> `RELEASED` (o `BLOCKED`).
Todo aspecto no probado en DAW real se declara explícitamente como **no confirmado en DAW**.
