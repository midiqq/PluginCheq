# PluginCheq — Diseño Matemático y DSP (`DSP_DESIGN.md`)

Especificación matemática de los motores de medición implementados en `src/dsp/` (C++20 puro, doble precisión en núcleo FFT/espectral, cero dependencias de GUI).

---

## 1. Función de Transferencia Dual-Channel (`TransferFunctionEngine`)
- **Estado:** `VERIFIED` (Automatizado)
- **Ventana:** Hann periódica ($w[n] = 0.5(1 - \cos(2\pi n / N))$) con solapamiento del 75% ($H = N/4$).
- **Tamaños de FFT soportados:** `1024`, `2048`, `4096`, `8192`, `16384`.
- **Espectros cruzados promediados exponencialmente:**
  $$\hat{S}_{xx}[k] = \alpha \hat{S}_{xx}[k] + (1-\alpha)|X[k]|^2, \quad \hat{S}_{yy}[k] = \alpha \hat{S}_{yy}[k] + (1-\alpha)|Y[k]|^2$$
  $$\hat{S}_{xy}[k] = \alpha \hat{S}_{xy}[k] + (1-\alpha)\big(X^*[k] Y[k]\big)$$
  donde $\alpha = e^{-\Delta t / \tau}$ según constante temporal configurable (`Fast` / `Medium` / `Slow`).
- **Estimadores:**
  - $H_1(f) = \hat{S}_{xy} / \hat{S}_{xx}$ (insesgado ante ruido aditivo en la salida `MEAS`).
  - $H_2(f) = \hat{S}_{yy} / \hat{S}_{yx}$ (insesgado ante ruido en la entrada `REF`, opcional para inspección).
  - **Coherencia ordinaria:** $\gamma^2(f) = \frac{|\hat{S}_{xy}|^2}{\hat{S}_{xx}\hat{S}_{yy}} \in [0, 1]$, con protección numérica ante piso de silencio ($\hat{S}_{xx} < 10^{-20}$).
- **Desenrollado de fase (Unwrap) y retardo de grupo:** Desenrollado continuo entre bines adyacentes con ponderación por coherencia; en la interfaz se soporta umbral `Blank %` estilo Smaart (desaturación progresiva y traza punteada bajo $\gamma^2 < \text{Blank}$).

---

## 2. Estimación de Retardo Sub-Muestra (`DelayFinder`)
- **Estado:** `VERIFIED` (Automatizado)
- **Algoritmo:** Correlación cruzada generalizada con ponderación de fase (**GCC-PHAT**):
  $$R_{xy}[\tau] = \mathcal{F}^{-1}\left\{\frac{X^*[k] Y[k]}{\max(|X^*[k] Y[k]|, \epsilon)}\right\}$$
- **Refinamiento sub-muestra:** Interpolación sinc con ventana de Hann sobre vecindad del pico entero mediante búsqueda por sección áurea (precisión verificada $< 0.05$ muestras) + detección de inversión de polaridad por signo del pico dominante.

---

## 3. Suavizado Fraccional de Octava (`SpectrumSmoothing`)
- **Estado:** `VERIFIED` (Automatizado)
- **Complejidad:** $O(N)$ estricto por cuadro mediante arreglo de sumas prefijas sobre potencias lineales, evitando sesgo logarítmico y manteniendo costo constante para $1/24$, $1/12$, $1/6$, $1/3$ y $1/1$ octava.

---

## 4. Motor de Dinámica de Doble Modo (`DynamicsEngine`)
- **Estado:** `VERIFIED` (Automatizado) / *Histéresis en estado `PROPOSED` (backlog)*
- **Alimentación temporal:** Bloques cronológicos **sin solapamiento** (`hopScratchRef_` / `hopScratchMeas_`), garantizando correspondencia exacta $1\text{ ms DSP} = 1\text{ ms real}$.
- **Sub-modo A — Curva Estática `Ramp (I/O)` (`-60 .. 0 dBFS`):**
  - Cuantización en 60 bines de $1\text{ dB}$, estimación de `Threshold` y `Ratio` por búsqueda de quiebre de pendiente máxima.
  - **`Auto-Null Makeup`:** Estima la ganancia lineal media en la zona no comprimida debajo del umbral ($\hat{G}_{\text{makeup}}$) para permitir alinear el tramo lineal sobre la diagonal $1:1$.
- **Sub-modo B — Scope `Attack / Release` (`600 ms` @ `1 ms/punto`):**
  - Acumulador cuadrático exacto de $1\text{ ms}$ ($\sqrt{2 \cdot \overline{x^2}}$, libre de rizado para portadoras $\ge 500\text{ Hz}$) con pre-trigger circular de $50\text{ ms}$.
  - **Disparo automático de escalón:** Salto $\ge +4.5\text{ dB}$ sobre línea base previa y nivel $\ge -38\text{ dBFS}$.
  - **Medición de constantes de tiempo (63.2%, $1 - e^{-1}$):** Interpolación lineal sub-milisegundo desde el inicio del escalón hasta $0.632 \cdot \text{GR}_{\min}$ (`Attack ms`) y desde la caída del escalón hasta la recuperación del $63.2\%$ hacia $0\text{ dB}$ (`Release ms`).
- **Factor de Cresta (`Crest Factor`):** Seguidores de pico y RMS con constante de decaimiento de amplitud igualada ($\tau = 300\text{ ms}$, usando $\tau/2 = 150\text{ ms}$ sobre la señal cuadrática $x^2$) para evitar cruce espurio $\text{Peak} < \text{RMS}$ durante recuperaciones.

---

## 5. Motor de Distorsión Armónica (`HarmonicEngine`)
- **Estado:** `VERIFIED` (Automatizado, 1 tono estacionario)
- **Ventana:** Blackman-Harris de 7 términos ($a_0 = 0.27105 \dots a_6 = 0.000014$), lóbulos laterales $< -180\text{ dB}$ para aislar armónicos débiles sin fuga espectral.
- **Extracción:** Interpolación parabólica de pico sobre magnitud lineal para $f_0$ y armónicos $H_2 \dots H_8$, integración de potencia en banda estrecha alrededor de cada orden para `THD % / dB` y sustracción de potencia fundamental sobre potencia total para `THD+N %`.

---

## 6. Barrido Continuo de Armónicos — Vista `Hammerstein`
- **Estado:** `PROPOSED` (En fase de especificación con el usuario; aún no implementado en código).
