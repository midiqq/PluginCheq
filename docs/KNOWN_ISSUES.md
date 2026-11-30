# PluginCheq — Problemas Conocidos y Limitaciones (`KNOWN_ISSUES.md`)

Registro transparente de limitaciones actuales, elementos pendientes de verificación manual y riesgos monitoreados.

---

## 1. Limitaciones de Verificación Actuales
- **KI-01 (Verificación en DAW en vivo — Pendiente de usuario):** Los commits recientes (`dc8eb10` Coherencia Smaart y `2bf27a5` Dynamics Attack/Release) pasaron el 100% de pruebas automatizadas C++/JUCE, pero **no están confirmados aún en sesión real de Ableton Live 12 / Reaper** por el usuario.
- **KI-02 (Instalación en carpeta protegida de Windows):** Copiar el bundle a `C:\Program Files\Common Files\VST3\PluginCheq.vst3` exige elevación UAC de Administrador mediante `dist\INSTALAR_VST3.bat`.

---

## 2. Limitaciones Técnicas de Diseño Conocidas
- **KI-03 (Medición de Release ante silencio absoluto):** En `DynamicsEngine` (`Attack / Release`), la recuperación de ganancia (`GR = Out - In`) solo es observable mientras la señal de entrada post-escalón conserva energía por encima de `-54 dBFS` (p. ej. un escalón de `-4 dBFS` bajando a `-30 dBFS`, o material musical continuo). Si la señal cae a silencio digital total (`-inf dBFS`), la ganancia instantánea del compresor deja de ser observable en la salida y el marcador de `Release` se detiene limpiamente sin inventar lecturas.
- **KI-04 ( Portadoras sub-250 Hz en scope de 1 ms):** El detector cuadrático de `1 ms` es libre de rizado a partir de `~500 Hz` y aplica suavizado ligero (`1.5 ms`) para graves; con senoidales puras de muy baja frecuencia (`< 100 Hz`), el semi-período supera `5 ms` y puede introducir modulación de envolvente intrínseca a la física de la señal.
- **KI-05 (`InterPluginBus` limitado al mismo proceso de audio):** El bus lock-free en memoria compartida conecta instancias dentro del mismo proceso host; si un DAW aísla cada plugin en procesos *sandbox* separados (p. ej. bridging externo en Reaper/Bitwig), debe utilizarse el ruteo nativo `Sidechain -> Main` del DAW.

---

## 3. Funcionalidades en Backlog / Pendientes de Aprobación
- **Vista `Hammerstein` (`H1..H5` en barrido):** En fase de especificación (`PROPOSED`).
- **Histéresis Up vs. Down en `Dynamics -> Ramp`:** Marcada *al pendiente* por decisión de diseño hasta evaluar impacto visual.
- **Migración estética estilo Teenage Engineering:** Programada para después de cerrar el Paso Funcional 3 (`Hammerstein`).
