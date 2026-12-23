# Decisiones de arquitectura — AUGUR-5 "3340"

Formato: contexto → decisión → consecuencias. Las más recientes van al final.

## D-001 · Dependencias como git submodules (2026-09-25)
JUCE 8.0.15 y Catch2 v3.16.0 en `external/`, fijados a tag. Alternativa descartada: `FetchContent` (descarga JUCE en cada build limpio y no funciona sin red). Actualizar = `git -C external/JUCE checkout <tag>` + commit.

## D-002 · CMake Presets + Ninja
`win-debug/win-release` (MSVC x64) y `mac-debug/mac-release` (universal arm64+x86_64). Ninja da builds rápidos y `compile_commands.json`. En Windows el preset usa `architecture.strategy = external`: CMake Tools carga el entorno de MSVC por su cuenta.

## D-003 · Runtime de MSVC estático (`/MT`)
El plugin se tiene que cargar en cualquier PC, aunque no tenga el VC++ Redistributable instalado (la computadora con Ableton del usuario, clientes). Costo: binario un poco más grande. Se aplica a todo el proyecto para evitar mezclar runtimes.

## D-004 · Identidad del plugin (inmutable)
`PRODUCT_NAME "AUGUR-5"`, empresa **TONAL LAB**, fabricante `Tnlb`, plugin `Au53`, bundle `com.tonallab.augur5` (cambiado el 2026-09-26, antes del primer uso en un DAW; antes era `Augr` / `com.auguraudio.augur5`). Los DAWs guardan proyectos y presets con estos valores; cambiarlos después del release rompe las sesiones de los usuarios. "3340" es el nombre del modelo y solo aparece en la GUI (las comillas no son válidas en nombres de archivo).

## D-005 · Formatos y cobertura de DAWs
- VST3: Ableton, Cubase/Nuendo, FL Studio, Reaper, Bitwig y Studio One (Windows y macOS).
- AU: Logic y GarageBand (y los demás hosts de macOS que lo prefieran).
- Standalone: para probar sin DAW.
- Pendiente de evaluar: **CLAP** (clap-juce-extensions; Bitwig, Reaper y FL lo aceptan) y **AAX** (Pro Tools; requiere SDK de Avid, cuenta de desarrollador y firma PACE/iLok). Windows ARM64 también queda para más adelante.

## D-006 · MIDI sample-accurate sin asignar memoria
El bloque se renderiza en tramos entre eventos MIDI. Los bytes MIDI se leen directamente de `MidiBufferIterator` sin construir `juce::MidiMessage`, así que no hay allocations en el hilo de audio. Se cumple con cualquier tamaño de bloque, incluidos bloques más grandes que el anunciado en `prepareToPlay`.

## D-007 · Depuración
Windows: `cppvsdbg` (lee los PDB de MSVC de forma nativa). macOS: CodeLLDB.

## D-008 · IDs de parámetros tomados del diseño de GUI
`plugin/Parameters.h` es la fuente única de IDs (vienen del diseño de GUI). Cada parámetro se registra en el APVTS en la fase donde su DSP existe, para que ningún control esté "muerto". Todos usan `ParameterID { id, 1 }`; la versión solo sube si cambia el significado. Desde 2026-09-25 están registrados todos, porque el motor completo ya existe.

## D-009 · Estado versionado
`getStateInformation` escribe `stateVersion` (hoy 1) en el ValueTree. `setStateInformation` ignora XML de otro tipo; las migraciones se agregan cuando cambie el formato.

## D-010 · Arquitectura del motor (2026-09-25)
- Todas las voces corren a una tasa interna ≥ 88.2 kHz: 2x cuando el host está a 44.1 o 48 kHz y 1x en 88.2, 96 y 192 kHz. La suma estéreo baja a la tasa del host con **un solo** decimador FIR halfband (127 taps, Kaiser β=10, ~100 dB). Así el filtro no lineal, el drive y el FM a audio rate no generan aliasing audible, y la decimación se paga una vez y no por voz.
- Los efectos (chorus BBD, delay de cinta y reverb FDN de 8 líneas) corren a la tasa del host.
- El control se actualiza cada 32 samples de host según un contador global. Las señales de control (parámetros suavizados y LFO) se calculan para el chunk completo, así que el render es **bit-idéntico** sin importar cómo corte el DAW los bloques. Un test lo verifica.
- Latencia reportada al host: (63 + 8) / 2 = 35 samples a 44.1/48 kHz, y 8 samples a 1x.

## D-011 · VCO: BLEP/BLAMP de tabla con eventos sub-sample
- Núcleo de rampa con curvatura cuadrática, **tiempo muerto de descarga** (CEM3340 ≈ 1.6 µs, SSM2030 ≈ 3 µs) y trim de HF. Triángulo por waveshaper y pulso por comparador, ambos derivados de la rampa.
- Eventos con posición exacta dentro del sample: reset, flanco del pulso, ápice del triángulo, fin del tiempo muerto y hard sync. Se corrigen con residuos BLEP/BLAMP (sinc de 16 taps, Kaiser β=11.2, 512 fases).
- **Bug encontrado por medición:** la interpolación lineal cruzaba el salto del residuo en t = 0 (−70 dB de aliasing y picos de 1.9). Se corrigió guardando la tabla por segmentos de tap.
- **Medido** (test `[aliasing]`, peor componente no armónica en 20 Hz–20 kHz, a la tasa interna):

| f0 | saw 88.2k | pulse 88.2k | saw 96k | pulse 96k |
|---|---|---|---|---|
| 1001.7 Hz | −150.6 dB | −152.7 dB | −152.3 dB | −153.3 dB |
| 3001.7 Hz | −136.6 dB | −140.2 dB | −138.0 dB | −141.9 dB |
| 7012.3 Hz | −117.9 dB | −144.1 dB | −119.7 dB | −139.7 dB |

  Objetivo (< −100 dB) cumplido. Falta: medir con FM y PWM a audio rate, y el sistema completo con el decimador (tools/analyze_vco.py).

## D-012 · Filtro: ZDF semi-implícito (desde D-045: + un paso de Newton)
Cuatro integradores `tanh(in − out)` con lazo de realimentación resuelto exactamente sobre las ganancias secantes del sample anterior (método Mystran). La versión de 2 iteraciones costaba 3.3 veces más CPU sin diferencia en los tests. La autooscilación empieza en RESONANCE ≈ 0.8 (CEM) y ≈ 0.83 (SSM), con 0.27 y 0.20 rms. Las constantes de los modelos son **provisionales** hasta calibrar contra grabaciones.

## D-013 · GUI nativa en JUCE, calcada del mockup
El paquete de diseño se declara "reference mockup". Replicamos sus valores (colores, tamaños, sombras y posiciones del artboard de 1536×1024) en componentes JUCE nativos, sin incrustar un WebView: es más estable en todos los DAWs, no depende de WebView2 y pesa menos. El lienzo se escala completo (60–150%, y redimensionable con proporción fija). Fuentes OFL incrustadas: Jost, Michroma y JetBrains Mono (licencias en `plugin/resources/fonts`). Desviación consciente: la barra AMOUNT de la matriz se rellena **desde el centro**, porque es bipolar.

## D-014 · Parámetros añadidos fuera del panel
`osc_model` (VCO REV 3 CEM3340 / REV 1 SSM2030) y `pb_range` (rango del pitch bend). Están en SETTINGS para no alterar el diseño.

## D-015 · CPU — pendiente (medido, fuera de objetivo)
`augur_render --bench`: 5 voces a 48 kHz = **24.9%** de un núcleo (objetivo < 5%). Costo por muestra interna: VCO ≈ 56–68 ns, filtro ≈ 115 ns. Plan: procesar 4 voces por instrucción SIMD (SSE/NEON) en VCO, filtro y envolventes; calcular el pitch por chunk cuando no hay modulación a audio rate; y medir otra vez.

## D-016 · VCO reconstruido a partir del hardware (2026-09-25)
Basado en [prophet5_vco_analysis.md](prophet5_vco_analysis.md) (manual de servicio Rev 3 + datasheet CEM3340).
- **CEM3340 = núcleo triangular** (`Cem3340Vco`): capacitor entre 0 y Vcc/3 con carga y descarga asimétricas (tolerancia de simetría de la unidad), retardo del comparador (el triángulo sobrepasa sus umbrales, así que los agudos se desafinan hacia abajo y hay escalón a mitad de la sierra), conversor tri→saw con errores de ganancia y offset, pulso por comparador con flanco de bajada más lento, y sync del Prophet por descarga del capacitor (PNP, retención de ~4.4 µs).
- **SSM2030 = núcleo de rampa** (`Ssm2030Vco`): el modelo anterior, ahora con la misma interfaz.
- **Ley exponencial por unidad** (`ExpoConverter`): error de afinación, error de escala y caída por resistencia de emisor.
- **Capa digital del Prophet:**
  - autotune simulado (conteo de periodo a 2.5 MHz, SAR sobre el DAC de 14 bits, medición en C3–C9 y extrapolación a C0–C2, interpolación por nota);
  - CV cuantizada a 1/128 de semitono;
  - droop del S/H (0.5 mV cada 6 ms);
  - ruido de CV en la base del convertidor exponencial.
- **Mixer CA3280 diferencial** (`ota::mix`): saw en (+), pulso en (−), triángulo level-shifted ±5 V, con los valores de resistencia del esquema. Acople AC con su DC exacto más un residuo aprendido.
- **Poly-mod OSC B** a través de su propio par diferencial, conservando su DC como en el hardware.
- **Acople AC entre VCF y VCA** (C4165), con carga que persiste entre notas: notas repetidas sin golpe de DC (< −60 dBFS).
- **OSC B LO FREQ corregido a −7.5 octavas**, con el rango de INIT FREQ duplicado.
- **Opción "Vintage 7-bit knobs"** (SETTINGS): digitalización de las perillas de panel a 128 pasos con la histéresis de dos pasos del software Rev 3.
- **PWM a audio rate limitado en banda:** umbral de PW interpolado con Catmull-Rom (un sample tarde) y cruces resueltos con Newton protegido.

**Mediciones** (tests `[aliasing]`, peor componente no armónica en 20 Hz–20 kHz, a la tasa interna):

| Caso | Resultado |
|---|---|
| CEM3340 saw / tri / pulso, 1–7 kHz, 88.2 y 96 kHz | −138 a −164 dB |
| PWM a audio rate (±35 % a 377 Hz) | −134.9 dB |
| Sync del Prophet | −142.5 dB |
| FM exponencial a audio rate (±3 semitonos a 377 Hz) | −102.3 dB (margen chico; el siguiente paso es interpolar el pitch dentro del sample) |
| SSM2030 | −100.8 a −152 dB |

- **Afinación tocada** (motor completo, edad 0): dentro de ±2 cents en C2, C4 y C6 con ambos modelos.
- **Sin autotune:** la unidad típica cae −2.2 cents en C7 y −8.5 en C9, emergente del comparador y la resistencia de emisor.

**CPU:** 5 voces a 48 kHz = **11.7–12.2 %** de un núcleo (antes 25 %). Objetivo < 5 %: sigue pendiente el SIMD.

**Pendiente conocido:** la primera nota después de cargar el plugin puede llevar un escalón de DC de hasta −45 dBFS por debajo de 25 Hz. Se debe a la saturación del filtro con la carga del C4165 aún no establecida. Desaparece desde la segunda nota.


## D-017 · Pitch dentro del sample, golpe de DC, asignación de voces y CPU (2026-09-26)
- **FM a audio rate:** la tasa de carga del VCO (CEM3340) y el incremento de fase (SSM2030) varían linealmente dentro de cada sample. Los tiempos de evento se resuelven con la ecuación cuadrática exacta. Aliasing de FM: **−102 → −141 dB**.
- **Golpe de la primera nota:** los capacitores de acople (DC del mixer y C4165 entre VCF y VCA) se "cargan" al preparar el plugin, al cargar una sesión y al cambiar de preset. Una voz se ejecuta en silencio y se mide la media real con ventana de Hann, no con un filtro de un polo, que seguía el rizado. Se copia la carga y el estado del filtro a las demás voces, y una voz que despierta toma el estado de una activa. Primera nota: **−40 → −61 dBFS** en el peor caso (filtro a 25 Hz, nivel máximo).
- **Bug corregido:** las notas del primer bloque, o justo después de cambiar VOICES/UNISON, se asignaban con parámetros viejos y luego se soltaban. La asignación usa ahora siempre los parámetros vigentes, y bajar VOICES solo suelta las voces sobrantes.
- **CPU** (5 voces a 48 kHz, 2x): **12.1 % → 8.5 %**; 8 voces 17.3 % → 12.2 %; reposo 1.8 % → 0.8 %.
  - Las voces en silencio solo avanzan el drift.
  - Caché de constantes por chunk.
  - OSC B se omite si es inaudible y nada lo usa.
  - Camino rápido en línea en los VCOs.
  - **La mitad posterior de la voz** (drive, exp2 del cutoff, filtro, acople, VCA, paneo) **corre con SIMD, 4 voces por instrucción** (SSE2/NEON), idéntica al filtro escalar (test: diferencia 0).
  - Medido sin mejora y descartado: `/fp:fast` e intercalar voces muestra a muestra.
  - Lo que falta para llegar a < 5 % es la mitad frontal: los VCOs, 2.6 %, orientados a eventos.

## D-018 · TONAL LAB y librería de fábrica (2026-09-26)
- Empresa **TONAL LAB**: fabricante en los DAWs, código `Tnlb`, bundle `com.tonallab.augur5`, leyenda "A TONAL LAB INSTRUMENT" en el panel y presets de usuario en `TONAL LAB/AUGUR-5/Presets`.
- **Librería base, 66 sonidos + Init**, enfocada a progressive y melodic techno:

| Categoría | Sonidos |
|---|---|
| Bass | 8 |
| Lead | 8 |
| Pad | 8 |
| Pluck | 9 |
| Keys | 7 |
| Stab | 6 |
| Arp | 6 |
| Drums | 9 |
| Atmos & FX | 7 |

  Los nombres son propios, sin nombres de artistas. Los delays están a ~123 BPM y la mod wheel abre el filtro en la mayoría.
- **Plucks** (prioridad): envolvente RC de filtro rápida y profunda, velocity→brillo, keytrack y un blip de poly-mod de la envolvente al pitch de OSC A en el ataque.
- **Drums** sintetizados con el propio motor: barrido de pitch vía matriz (FILTER ENV → OSC FREQ), ruido y dos pulsos inarmónicos.
- **Auditoría** (`augur_preset_audit`, también en la CI): cada preset pasa por el procesador real con notas de su categoría, con un procesador nuevo por preset para que sea determinista. Falla si hay silencio, valores no finitos o saturación.
- **Nivelación** (`tools/level_presets.py`): volumen de corto plazo (RMS máximo en 50 ms) a −18 dB para lo melódico; drums −16 (bombo/tom), −20 (snare) y −25 (clap, rim, hats, cowbell); pico ≤ −3 dBFS.

## D-019 · Arpegiador (2026-09-26)
- Modos UP, DOWN, UP-DOWN (sin repetir las notas de giro), RANDOM y ORDER (orden tocado); 1–4 octavas.
- Rate 1/4 … 1/32 con puntillos y tresillos; gate de 2–100 % del paso; swing de 0–50 % en los pasos impares; latch (un acorde nuevo reemplaza al retenido).
- **Reloj en beats derivado del contador absoluto de muestras.** Cada evento cae en una muestra exacta y el resultado es bit-idéntico sin importar cómo el host corte los bloques (test).
  - Con transporte en marcha sigue la rejilla de la canción: espera la siguiente línea y se recoloca en loops o saltos.
  - Parado, arranca en la primera tecla con el BPM del host.
- Las notas del arpegio entran por la misma asignación de voces que el teclado (poly, mono, unison y legato siguen valiendo).

## D-020 · Modelos de filtro, pendiente/modo y HPF (2026-09-26)
- El filtro de voz ofrece cinco modelos, todos ZDF semi-implícitos y en SIMD de 4 voces:

| Modelo | Topología | Carácter |
|---|---|---|
| REV 3 (CEM3320) | Escalera | Original |
| REV 1 (SSM2040) | Escalera | Original |
| CASCADE | Escalera OTA 4 polos | Etapas más limpias, entrada más saturada, resonancia suave |
| MULTIMODE | SVF con integradores saturables | 12 dB, o 24 dB con dos secciones Butterworth, resonancia en la segunda |
| BITE | Sallen-Key 2 polos, saturador dentro del lazo de realimentación positiva | Estilo Korg35: agresivo y chillón |

  - BITE solo tiene LP/HP; el HP lleva un polo extra a la salida para mantener 12 dB/oct.
- **Pendiente 24/12 dB y modo LP/BP/HP** en la escalera, mezclando la entrada y las cuatro salidas de etapa (enfoque Xpander). El BP está normalizado a ganancia 1 en el corte.
- **HPF post-filtro** de 2 polos (Q 0.707) de 10 a 2000 Hz, apagado a 10 Hz.
- Tests:
  - estabilidad con cutoff aleatorio a resonancia 1.1 en los 5 × 3 × 2 casos;
  - respuesta LP/HP/BP y pendiente medida (12 dB ≈ 12, 24 dB ≈ 24);
  - auto-oscilación de BITE;
  - HPF.
- CPU (5 voces, 48 kHz): **8.3–9.0 %** en todos los modelos, sin cambio respecto a D-017.
- Constantes provisionales, a calibrar con grabaciones.

## D-021 · Prueba de uso prolongado (2026-09-26)
- `augur_preset_audit --soak "<preset>" <segundos>` toca acordes (1 s sí, 1 s no) con el procesador real y reporta cada 10 s:
  - nivel y agudos (primera diferencia) en los silencios;
  - nivel y brillo de las notas;
  - el bloque más lento.
- Con 69 presets × 60 s y "Warm Horizon" × 180 s no hay nada que se acumule con el uso: los silencios y el brillo quedan iguales del inicio al final.
- Los picos de tiempo por bloque son aleatorios entre corridas (planificador del SO), no del motor.

## D-022 · Modulación y osciladores extra (2026-09-26)
- **MOD ENV**: tercera envolvente RC por voz (ADSR), fuente de la matriz.
- **LFO 2 por voz**: seno, triángulo, sierra ↑, sierra ↓, cuadrada, S&H y aleatorio suave.
  - Con RETRIG, cada nota arranca en fase 0 (poly). Sin él, la voz arranca en la fase del reloj libre del motor, calculada en la posición exacta dentro del chunk, así que es independiente del corte de bloques.
  - Sync a tempo con las divisiones del LFO 1.
  - Su velocidad es destino de la matriz, por voz.
- **Matriz de 8 slots** (mm5–mm8 nuevos). A las listas solo se les añaden entradas al final, para que los presets guardados sigan valiendo.
  - Fuentes nuevas: MOD ENV, LFO 2, KEYTRACK, NOTE RANDOM.
  - Destinos nuevos: FM AMOUNT, RING, SUB, DRIVE, OSC 1/2 LEVEL, NOISE LEVEL, LFO 2 RATE.
- **FM lineal (cross-mod) OSC B → OSC A**: la frecuencia se mueve alrededor de la portadora, hasta ±3× a fondo, así que la afinación se mantiene mientras crecen las bandas laterales.
  - Pasa por el pitch del VCO muestra a muestra, con el mismo solver de eventos: tasa lineal dentro de la muestra, D-012.
  - `fastmath::log2` nuevo, con error < 2e-6.
- **Ring mod**: OSC A × OSC B, las dos señales AC del mezclador.
  - Sin banda limitada propia: el producto de dos señales limitadas a Nyquist puede plegar sumas por encima. Con 2x de sobremuestreo y armónicos en 1/n queda bajo, pero no se garantiza −100 dB. Es un compromiso aceptado, igual que en el hardware digital de referencia.
- **Sub oscilador**: flip-flop disparado por los resets de OSC A (−1 o −2 octavas). Los escalones van con BLEP en la misma línea de tiempo y latencia que las salidas del VCO: sin aliasing de la cuadrada y alineado en fase con la sierra.
- Tests:
  - frecuencia del sub (−1/−2 oct, ±0.3 %);
  - FM y ring finitos y audibles;
  - mod env → pitch y LFO 2 → nivel;
  - **bit-idéntico con todo activado y bloques aleatorios**.
- CPU: 5 voces 8.6 % → **9.3 %**.

## D-023 · Efectos: FUZZ, phaser, modos de chorus, delay sync/ping-pong, plate (2026-09-26)
- **Orden de la cadena**: FUZZ (sobre el bus sobremuestreado, antes del decimador) → decimador → PHASER → CHORUS → DELAY → REVERB (HALL o PLATE). Cada efecto entra y sale con fundido y solo cuesta CPU mientras suena.
- **FUZZ**: topología clásica del pedal "sustainer" de 4 transistores:
  - dos etapas de recorte con diodos en la realimentación, cada una con HP de acople y LP del condensador de realimentación;
  - tone stack pasivo con mezcla LP 410 Hz / HP 1850 Hz, que da el hueco de medios del sonido "melancólico";
  - etapa de recuperación.
  - Recortador algebraico x/√(1+x²), con curva de diodo y ADAA de primer orden: la antiderivada es √(1+x²), así que no necesita exp ni log.
  - **8x de sobremuestreo interno** (768 kHz a 48 kHz), con half-bands de 27/19/19 taps dimensionados por etapa (`Util/HalfbandFir.h`, plantilla float/SIMD).
  - **Aliasing medido a sustain máximo: −120 a −123 dB**. Con 2x y tanh+ADAA daba −45 a −65 dB, y con 4x −72 a −86 dB.
  - L/R en un solo registro SIMD. CPU con el fuzz activo: +3.5 % (antes de optimizar, +6.4 %).
- **PHASER**: 6 all-pass de primer orden barridos exponencialmente (hasta 120 Hz–4 kHz), con realimentación saturada y el canal R desfasado 90° en el LFO.
- **CHORUS**: modos FREE (perillas), I (0.513 Hz), II (0.863 Hz) e I+II (9.75 Hz, 3.3–3.7 ms). Son los valores del ensemble BBD clásico de dos botones: 1.66–5.35 ms en los modos I y II.
- **DELAY**:
  - sync a tempo con 12 divisiones, de 1/32 a 1 compás, con puntillos y tresillos (1/8D por defecto);
  - ping-pong: la entrada va a L y cada repetición cruza de lado (test).
- **PLATE**: tanque de figura 8 de Dattorro (JAES 1997) escalado a cualquier frecuencia de muestreo y por SIZE. El decay se aplica dos veces por mitad del tanque y la ganancia sale del RT60 pedido: **RT60 medido con integración de Schroeder dentro de ±30 %** (test a 1 y 3 s).
- Test de determinismo con todos los efectos activos y bloques aleatorios: bit-idéntico.

## D-024 · Modos de calidad ECO / GREAT / DIVINE y render offline (2026-09-26)
- **ECO** = 1x, **GREAT** = frecuencia interna ≥ 88.2 kHz (2x a 44.1/48 kHz, como hasta ahora) y **DIVINE** = ≥ 176.4 kHz (4x a 44.1/48 kHz). El 4x usa una etapa half-band de 27 taps (4x→2x) antes del decimador de 127 taps.
- **OFFLINE QUALITY** (SAME / DIVINE, por defecto DIVINE): al exportar desde el DAW (`isNonRealtime`) el motor pasa a DIVINE.
- El cambio reconstruye las voces:
  - en tiempo real se hace fuera del hilo de audio, con el procesamiento suspendido (`AsyncUpdater`);
  - en offline se hace directamente, porque no hay deadline.
  - Luego se precargan los condensadores de acople (warm-up) y se reporta la latencia nueva al host: kernels BLEP + decimadores, calculada por modo.
- `getTailLengthSeconds` = 12 s, para que los renders conserven las colas de delay y reverb.
- CPU a 48 kHz, 5 voces:

| Modo | CPU |
|---|---|
| ECO | 4.7 % |
| GREAT | 9.3 % |
| DIVINE | 17.2 % |

- Tests:
  - tabla de factores por frecuencia de muestreo;
  - bit-idéntico con bloques aleatorios en 1x/2x/4x;
  - repliegue del filtro saturado (DRIVE 1, resonancia 0.6, nota de 1568 Hz):

| Modo | Repliegue |
|---|---|
| ECO | −40 dB |
| GREAT | −47 dB |
| DIVINE | −51 dB |

- **Hallazgo:** con DRIVE a fondo, la saturación de la entrada del filtro y de sus etapas es ahora el límite de aliasing del motor (los VCOs están en −138 dB). Pendiente: ADAA en el DRIVE, que requiere compensar la caída de agudos que introduce a 2x.

## D-025 · Corrección: silbido / "crush" agudo con resonancia y keytrack (2026-09-26)
- **Síntoma reportado:** después de un rato de uso se oye un silbido o "crush" muy agudo, "como viejo".
- **Causa** (medida con `[.diag]`):
  - Con KEYTRACK y notas agudas, el corte se clavaba en 0.45 × la frecuencia interna (43 kHz en GREAT).
  - Ahí la resonancia sonaba ultrasónica y se intermodulaba con los armónicos de la nota, generando tonos no armónicos audibles. Con esta nota de prueba: **6.6 kHz a −9 dB** en GREAT. En ECO lo más fuerte de la salida era un silbido de ~19.9 kHz.
- **Corrección:** el corte llega como máximo a **20 kHz**, el rango del instrumento, y nunca pasa de 0.35 fs (16.8 kHz en ECO a 48 kHz).
  - Mismo parche: el peor tono no armónico bajo 15 kHz baja de **−9 a −37 dB** en GREAT y a **−61 dB** en DIVINE.
  - Test de regresión incluido.
- **Otras causas descartadas** con la prueba de uso prolongado (D-021): no hay acumulación de ruido ni deriva de afinación, y los denormales ya se eliminan.

## D-026 · Modos de voz DUO y trims por voz (2026-09-26)
- **VOICE MODE**:
  - POLY: como hasta ahora.
  - DUO: cada nota toca dos voces, desafinadas en sentidos opuestos (hasta ±25 cents con VOICE DETUNE) y abiertas en estéreo. La polifonía se reduce a VOICES/2.
  - Cambiar de modo suelta las notas, igual que al pasar de poly a mono.
- **TRIMS** (como los trimmers por voz de Diva): afinación ±50 cents y corte ±1 octava para las voces 1–8; las voces 9–16 reutilizan los mismos de forma cíclica. Se suman a la huella analógica de cada voz, no la reemplazan.
- Tests:
  - DUO: 2 voces por nota, 4 con dos notas, y todas se liberan al soltar;
  - trim de afinación medido: +50 cents ±2 en su voz y 0 ±1 en las demás.

## D-027 · Panel ampliado (2026-09-26)
- El lienzo pasa de 1536×1024 a **1536×1400**: el diseño original intacto más dos filas nuevas, todo en una sola vista (decisión del usuario: "Ampliar el panel").
  - Fila 4: ARPEGGIATOR · LFO 2 · MOD ENV (con curva) · OSC + (SUB, RING, FM B›A, octava del sub) · HPF / VOICE (HPF, POLY/DUO, QUALITY).
  - Fila 5: FUZZ · PHASER · FX OPTIONS (modo de chorus, sync/división/ping-pong del delay, HALL/PLATE) · VOICE TRIMS (8 × afinación y corte).
- Cambios en paneles existentes:
  - FILTER: MODEL pasa a menú desplegable (5 modelos) y se añaden SLOPE y MODE.
  - MATRIX: páginas 1-4 / 5-8.
- Widget nuevo `ParamChoiceBox`: desplegable ligado a un parámetro choice/int.
- Escala por defecto 65 % (998×910 px); tamaños de 50 % a 125 % en SETTINGS, donde también está "Render offline in DIVINE quality".
- `augur_preset_audit --snapshot panel.png 2` renderiza el editor a PNG, para revisar el diseño sin abrir un DAW.
- pluginval estricto 10: SUCCESS.

## D-028 · Librería ampliada: 162 sonidos (2026-09-26)
- **94 sonidos nuevos** (`plugin/PresetsExpansion.inc`), construidos sobre el motor ampliado. Total: 162 + Init.

| Categoría | Nuevos | Qué usan |
|---|---|---|
| Signature | 12 | El FUZZ como protagonista melancólico, con phaser, plate y DUO |
| Bass | 12 | Sub, CASCADE, BITE ácido, FM knock, reese DUO, LFO 2 sincronizado, 12 dB |
| Lead | 10 | BITE, FM, ring, DUO, flauta con MOD ENV → ruido |
| Pad | 12 | Multimodo BP/HP, plate, DUO, phaser, S&H suave, HPF |
| Pluck | 12 | FM con MOD ENV, NOTE RANDOM, ping-pong, BP |
| Keys | 7 | Tine FM con velocidad → FM, clav BITE, vibráfono con trémolo por LFO 2 |
| Stab | 7 | Delays con sync 1/8D y ping-pong |
| Arp | 10 | Arpegiador interno: modos, octavas, swing, latch, tresillos |
| Drums | 4 | Ring metálico, tom FM, shaker, sub boom |
| Atmos & FX | 8 | Drones con fuzz, S&H de computadora, riser de 8 compases por MOD ENV |

- Delays y LFO 2 sincronizados a tempo, así que los sonidos encajan en cualquier BPM del proyecto.
- **La auditoría ahora falla si un preset nombra un parámetro inexistente** (antes se ignoraba en silencio).
- Nivelación: `level_presets.py` recorre los dos archivos. Tres pasadas dejan todo en su objetivo, salvo dos sonidos percusivos que quedan 2–3 dB por debajo porque los limita el techo de pico.
- Soak de 30 s en los Signature: sin acumulación.
- CPU con 12 voces y todos los efectos: 24 % de un núcleo en promedio.

## D-029 · Panel en formato ancho (2026-09-26)
- A pedido del usuario (el panel de 1536×1400 no cabía en su pantalla), el lienzo pasa a **2608×1024**, en formato ancho para pantallas 16:9.
  - Las tres filas del diseño original quedan intactas a la izquierda.
  - Los módulos nuevos van en un bloque a la derecha, alineados con esas tres filas: ARP / LFO 2 / HPF-VOICE, luego MOD ENV / FX OPTIONS / VOICE TRIMS, luego FUZZ / PHASER / OSC +.
  - Cada panel conserva su distribución interna, centrada en su nuevo tamaño (tabla `expansionPanels`); controles y rótulos se mueven juntos.
- Escala por defecto 65 %: 1695×666 px, que cabe en 1920×1080 con la ventana del DAW.
- Al abrir, la ventana se limita al área útil de la pantalla, por si una sesión se guardó en un monitor más grande.
- Tamaños de 45 % a 100 %; mínimo 40 % (1043 px), para portátiles de 1366 px.

## D-030 · Octava por oscilador y legibilidad (2026-09-26)
- **OCTAVE** (−2 … +2) en OSC 1 y OSC 2 (`osc1_oct`, `osc2_oct`). Se suma en semitonos enteros a la parte digital del CV, junto con FREQUENCY, y pasa por la misma cuantización del DAC. Test: ±1 y ±2 octavas exactas (log2 ±0.003).
- **Legibilidad** (reporte del usuario: "las letras se ven muy chiquitas aunque aumente el tamaño"):
  - Los rótulos de 9–11 px del mockup quedaban en ~6 px en pantalla al 65 %. Ahora el texto pequeño crece ×1.32, el mediano ×1.18 y el grande ×1.06, con menos espaciado entre letras.
  - Rótulos y captions más claros, con más contraste sobre el fondo negro.
  - Todo texto que no cabe en su área se reduce solo (hasta el 60 %) en lugar de cortarse.
  - La etiqueta de cada perilla se limita al ancho de su perilla, así que nunca toca la vecina.

## D-031 · TAPE ECHO (multicabezal de cinta) y reverb de muelles (2026-09-26)
- Pedido del usuario: el reverb no le gustó; quiere algo tipo la unidad clásica de eco de cinta con muelles de los 70. No se usan sus marcas: el módulo se llama "TAPE ECHO" y la reverb "SPRING".
- **`SpringReverb`**: tres muelles. Cada uno es un lazo de realimentación alrededor de una cadena dispersiva de 48 all-pass estirados, H(z) = (a + z^-K)/(1 + a z^-K), con K ≈ fs/8 kHz y a = 0.62 (modelo de muelle de Parker y Välimäki).
  - La cadena retrasa más los graves, así que cada transitorio se convierte en el "chirp" característico del muelle.
  - En el lazo hay un retardo de ida y vuelta (37/43/51 ms), una caída a 4.5 kHz y una deriva aleatoria lenta del 0.3 %.
  - La entrada pasa por un HP de 180 Hz, porque el muelle es delgado en graves.
  - Salida: muelle 1 a L, muelle 2 a R y muelle 3 al centro.
  - RT60 medido dentro de ±40 % (test a 1.5 y 3 s). Es además el tercer tipo de la reverb principal (HALL / PLATE / SPRING): SIZE fija la tensión y DECAY el RT60.
- **`TapeEcho`**:
  - Cinta en bucle con cabeza de grabación y 3 de reproducción (1 : 1.95 : 2.9). REPEAT RATE va de 250 a 55 ms en la cabeza 1, con inercia de transporte: el cambio de velocidad desliza el pitch.
  - Wow de 0.55 Hz, flutter de 7.3 Hz y deriva aleatoria, con profundidad regulable.
  - Grabación: entrada con LP de 7 kHz y saturación de cinta suave y algo asimétrica; INPUT controla el drive.
  - Reproducción: ancho de banda 110 Hz–3.8 kHz y BASS/TREBLE (±) en el preamp. Como el preamp está antes del lazo, los controles también dan forma a las repeticiones.
  - INTENSITY llega a una ganancia de lazo de 1.15, así que se desboca en autooscilación, y la saturación lo contiene (test: pico acotado con todo al máximo).
  - Selector de 12 modos: 1–4 solo eco (H1, H2, H3, H2+3); 5–11 eco + muelles (H1, H2, H3, H1+2, H2+3, H1+3, todas); 12 solo muelles. Las cabezas 1 y 2 van algo abiertas en estéreo.
  - El muelle recibe la entrada más el eco.
- Cadena: … DELAY → TAPE ECHO → REVERB.
- Panel: fila nueva a lo ancho (lienzo 2608×1216; en pantallas de 1920 queda a la misma escala que antes). Incluye selector de modo, indicadores de cabezas y muelle, 8 perillas y un dibujo del bucle de cinta con las cabezas activas encendidas.
- Tests: posición de las cabezas por modo, runaway acotado, RT60 del muelle y determinismo con bloques aleatorios.
- CPU a 48 kHz: +2.9 % el tape echo con muelles, +1.8 % la reverb de muelles.
- 6 presets nuevos (168 sonidos): Dub Tape Chords, Runaway Tape Lead, Spring Tine Keys, Tape Loop Pad, Echo Chamber Pluck y Spring Drip Stab.

## D-032 · MASTER VOLUME y etiquetas completas (2026-09-26)
- **MASTER** (`master_volume`, −60 … +6 dB, por defecto 0 dB), en la cabecera junto a UNDO. Se multiplica por el LEVEL del preset con el mismo suavizado.
  - LEVEL (`amp_level`) sigue siendo parte de cada sonido: es su nivelación de volumen.
  - MASTER es global y no se guarda en presets: `PresetManager::isGlobalSetting` lo excluye (igual que QUALITY y OFFLINE QUALITY) al restablecer, cargar y guardar presets de usuario. Sí se guarda con la sesión del DAW.
- **Corrección** (reporte del usuario: "las letras se cortan de la mitad para abajo"): al agrandar el texto (D-030), la etiqueta de cada perilla quedaba más alta que el área de su componente y se recortaba. La perilla ahora reserva size + 42 px de alto (antes + 34) y un área de etiqueta de 20 px.

## D-033 · Packs de expansión, importar carpetas y corrección de volumen al cargar (2026-09-26)
- **Browser**: los presets de usuario se leen de forma recursiva y se muestran como árbol de carpetas (Pack > Género > preset) bajo "USER / EXPANSIONS".
  - "Install expansion pack (.zip)…": extrae solo `.augur5`, `.txt` y `.md`, y rechaza rutas con `..`, absolutas o fuera de la carpeta de presets.
  - "Add presets folder…": pedido del usuario, que solo podía añadir preset por preset. Copia todos los `.augur5` de una carpeta y sus subcarpetas, conservando la estructura bajo el nombre de la carpeta.
- **Corrección:** al cargar un sonido, el nivel (y todos los suavizadores) se deslizaba 20 ms desde los valores del sonido anterior, así que la primera nota tocada justo después de cargar salía con el volumen del preset previo. `warmUp()` ahora reinicia los suavizadores a los valores nuevos (test). Esto también afectaba a la medición de nivel de los plucks: la librería de fábrica se re-niveló.
- **`augur_preset_audit --level-pack <carpeta>`**: carga cada preset en el procesador real y mide pico y volumen. Ajusta `amp_level` hasta el objetivo guardado en el archivo (hasta 4 pasadas, sin superar −3 dBFS de pico) y falla con parámetros desconocidos, salida no finita o silencio.
- **Savanna Horn Lead** (Lead), pedido por el usuario: lead de bronce "trompeteante" con sierras desafinadas en unísono, un "scoop" de pitch al inicio de cada nota (MOD ENV → OSC 1/2 FREQ, −3 semitonos), filtro que se abre, legato con glide y vibrato retardado. No lleva nombres de artistas ni canciones.

## D-034 · AUGUR-5 Anthology Vol.1: 500 presets de pago (TONAL LAB) (2026-09-26)
- Producto aparte: **500 presets en 20 estilos** (25 por estilo).
  - Estilos: Techno, Melodic Techno, Progressive House, Deep House, House, Tech House, Minimal, Trance, Psytrance, Drum & Bass, Dubstep, UK Garage, Synthwave, Electro, Acid, Ambient, Downtempo & Lo-Fi, IDM, Future Bass y Dub Techno.
  - Prefijos por rol: BA, LD, PD, PL, CH, KY, AR, FX, DR.
- **Generación** (`tools/pack/make_anthology.py`): diseño por reglas y reproducible (semilla por estilo).
  - Arquetipos por rol: 9 de bajo (sub, rolling, reese, acid, FM, wobble, 808, pluck…), 9 de lead (incluido "horn", el lead trompeteante), 9 de pad, 7 de pluck, 6 de stab, 6 de keys, 6 de atmósfera, 5 de percusión y arps con el arpegiador interno.
  - Perfil por estilo: oscuridad, edad analógica, espacio, divisiones de delay, tipo de reverb y probabilidad de fuzz, tape echo, phaser y chorus; swing y modos/velocidades del arp.
  - Mod wheel → cutoff en casi todos.
  - Nombres propios de TONAL LAB, sin artistas ni marcas.
- **Control de calidad** (`augur_preset_audit --level-pack`): cada preset pasa por el procesador real y se nivela a su objetivo (−18 dB melódicos; percusión −16/−20/−25/−29 según tipo; pico ≤ −3 dBFS).
  - Resultado final: **500/500 dentro de rango**.
  - Correcciones hechas por lo que reveló la medición:
    - el arquetipo "pluck band-pass" tenía un transitorio de aguja (ahora es una banda estática);
    - la percusión metálica tiene objetivo −29 dB, por su factor de cresta;
    - el deslizamiento de nivel al cargar (D-033).
- **Distribución**: `tools/pack/build_zip.py` genera `packs/dist/TONAL LAB - AUGUR-5 Anthology Vol.1 (500 presets).zip` (328 KB, rutas portables `/` para macOS).
  - Instalación en el plugin: BROWSER > Install expansion pack (.zip), o descomprimir y usar "Add presets folder".
  - Verificado con `--install-pack` y `--import-folder`: 500 instalados y 500 visibles en el browser.
  - El zip no va al repositorio (`packs/dist/` en `.gitignore`); los presets fuente sí.

## D-035 · Versión 1.0.0 e instaladores (2026-09-26)
- Versión del producto **1.0.0**: la primera completa.
- **macOS** (`installer/mac/build_pkg.sh`, se ejecuta en la CI de macOS después de tests, pluginval y auval): `AUGUR-5 1.0.0 (macOS).pkg`, binarios universales (arm64 + x86_64), macOS 11+. El instalador tiene tres opciones:

| Opción | Destino |
|---|---|
| VST3 | `/Library/Audio/Plug-Ins/VST3` |
| AU | `/Library/Audio/Plug-Ins/Components` |
| App | `/Applications` |

  - Firma ad-hoc (sin Developer ID todavía). El postinstall quita la cuarentena y reinicia `AudioComponentRegistrar` para que Logic re-escanee.
  - Cómo firmar y notarizar con certificado: `installer/mac/README.md`.
- **Windows**: `AUGUR-5 1.0.0 (Windows).zip`, con el VST3 y el Standalone.
- Cada push sube los instaladores como artefactos. Un tag `v*` publica un **GitHub Release** con el .pkg y el .zip.

## D-036 · Rack de efectos de PYTHIA 32 y conversión de presets 1.0 (2026-10-06)
- AUGUR-5 conserva intacto su motor (VCO CEM3340/SSM2030, filtros, envolventes, poly-mod). Lo que se integra es el **rack de efectos** de PYTHIA 32 (`dsp/Rack/`), con los mismos tests de medición:
  - DRIVE (triodo 12AX7, diodo, cinta, wavefolder, crusher; 4x OS): alias < −170 dB.
  - CHORUS (Juno I / II / I+II, Dimension, Ensemble), PHASER (4–12 etapas), FLANGER (BBD o through-zero: −41.8 dB en el cruce).
  - TAPE ECHO (cabezas RE-201 1 : 1.90 : 2.75) con el **selector de 12 posiciones** y el tanque de muelles; REVERB (plate, room, hall, shimmer y **SPRING**, que es la de AUGUR); BUS COMP (dentro de ±0.2 dB).
  - DELAY (el delay estéreo de AUGUR) como una unidad más del rack.
- Orden: FUZZ en el bus sobremuestreado (fijo, antes del decimador) → las 8 unidades del rack **en cualquier orden** (se arrastran en la pestaña FX).
  - El orden es estado del plugin (`fxOrder` en la sesión y en los presets de usuario). Los presets de fábrica usan el orden por defecto.
  - El hilo de audio solo recibe permutaciones válidas (atómicos, sin locks).
- **Compatibilidad:** sesiones y presets 1.0 traen los ids viejos (`chorus_*`, `phaser_*`, `echo_*`, `reverb_*`). `LegacyEffects` los convierte al cargar.
  - El envío (send) pasa a crossfade con potencia constante: `mix = 2/π · atan(ratio)`.
  - Los ids viejos no se reutilizan nunca.
- **CPU** (48 kHz, 5 voces, GREAT):
  - Motor sin efectos: 9.9 % (antes 9.3 %; el rack en reposo cuesta 0.6 %).
  - Por efecto: delay +0.2 %, chorus/phaser/flanger +0.7 %, eco y comp +1.2 %, reverb +3.2 %, drive +3.9 %.
  - Los 8 a la vez: 21.3 %.
- **Niveles:** librería de fábrica re-nivelada (3 pasadas, 170 presets).
  - Tres drones de Atmos & FX quedan 0.7–1.8 dB bajo el objetivo, con LEVEL ya al máximo (+6 dB).
  - El pack Anthology: `--level-pack` ahora reescribe los presets con los ids del rack (358 de 500 traían efectos 1.0) y los vuelve a nivelar.
    - Resultado: 500/500 dentro de rango.
    - "FX Depth Ghost" (ruido filtrado) quedaba 4 dB bajo con LEVEL al máximo; se abrió su filtro de 1.1 a 2.6 kHz.
    - `make_anthology.py` sigue escribiendo los ids 1.0: después de regenerar hay que pasar `--level-pack`, que los convierte.

## D-037 · Interfaz blanca con pestañas y horizonte de frecuencias "AUGURY" (2026-10-06)
- Formato de la serie TONAL LAB (MANTIS-37, PYTHIA 32): canvas fijo de 1536 × 1024 escalado en una pieza; cabecera con presets y pestañas; páginas; franja de interpretación.
- Pestañas:

| Pestaña | Contenido |
|---|---|
| MAIN | Solo el panel clásico: osciladores (con octava), mixer, filtro (curva de respuesta en vivo), voces, poly-mod, LFO, envolventes y amplificador |
| MOD | Matriz de 8 slots, LFO 2 con su forma animada, envolvente de modulación y un **mapa de ruteo** (fuente → destino, grosor = cantidad) |
| ARP | Arpegiador, vista del patrón y teclado tocable |
| VOICE | Extras de oscilador y de filtro, motor (circuito VCO, calidad, modo de voz, bend, 7 bits) y calibración por voz |
| FX | Cadena reordenable y un editor grande por efecto, con su vista en vivo |
| AUGURY | Ver D-038 |

- **Las vistas en vivo de FX** (la "calidad Pythia"):
  - curva de transferencia (drive y las dos etapas del fuzz, más la respuesta del tone stack);
  - líneas BBD del chorus;
  - respuesta del phaser en su barrido real y peine del flanger con su retardo real;
  - repeticiones del delay (con ping-pong);
  - lazo de cinta con las cabezas activas, sus ms reales y el tanque de muelles;
  - decaimiento de la reverb y aguja de reducción de ganancia del compresor.
- **Tema claro minimalista:** fondo de escritorio gris cálido y tarjetas blancas; tinta para el texto; acento terracota (#c8552f) y pizarra (#3c6684).
  - Perillas blancas con arco de valor (bipolar desde el centro).
  - El valor exacto con unidades sustituye a la etiqueta mientras la perilla está bajo el cursor.
- **Horizonte AUGURY** (versión blanca del atardecer de MANTIS y la luna de PYTHIA):
  - Espectro real de la salida: FFT Hann de 2048 puntos, eje logarítmico de 30 Hz a 16 kHz, de −72 a 0 dB, con ataque rápido y caída lenta.
  - Se dibujan 18 crestas en perspectiva con tinta fina sobre papel. La más cercana, en terracota, lleva la **escala de frecuencias en Hz**.
  - Un sol pálido respira con el nivel, y una bandada de aves (el augur leía su vuelo) cruza el cielo y bate las alas más rápido cuando suena.
  - El audio llega por un FIFO sin locks (`AudioTap`).
- El teclado en pantalla y las ruedas envían MIDI por una cola sin locks (`UiMidiQueue`) que se reproduce al inicio del bloque. Nada de `MidiKeyboardState`, que usa un lock.
- **Revisión:** `augur_preset_audit --snapshot out.png 1 <pestaña>` (10–18 = cada efecto) produce las capturas que se revisan antes de cada commit.

## D-038 · AUGURY: morph de 4 esquinas y OMEN (2026-10-06)
- Lo que no tienen ni PYTHIA ni MANTIS. Son herramientas que trabajan sobre el sonido completo; el motor no cambia.
- **MORPH:** se captura un sonido en cada esquina de un campo XY y se "vuela" entre ellas.
  - Los parámetros continuos se mezclan con pesos bilineales en su rango normalizado (con sesgo), así que el cutoff se desliza en octavas y no en Hz.
  - Los interruptores y las listas siguen a la esquina de mayor peso. Las esquinas vacías no participan.
  - No se mueven los ajustes del instrumento (MASTER, calidad), los trims de calibración, el bend, el circuito del VCO ni los 7 bits.
- **OMEN:** variación reproducible del sonido actual.
  - Cada grupo desbloqueado (osciladores, mixer, filtro, envolventes, modulación, efectos) camina al azar con semilla; AMOUNT fija el tamaño del paso.
  - Guardas para que siga siendo tocable: cutoff ≥ 180 Hz, resonancia ≤ 0.82, ataque ≤ 1.2 s, sustain ≥ 0.15, mezclas de efecto ≤ 60 %, sin freeze, al menos una forma de onda por oscilador. Los efectos encendidos siguen encendidos.
- Todo pasa por la ruta que notifica al host: automatización, UNDO y presets lo ven.
- Las esquinas se guardan con la sesión (estado v2).
- **Medido** (`augur_preset_audit --check-augury`), 10/10:
  - las esquinas reproducen su sonido exacto;
  - el centro es la media;
  - la misma semilla da la misma variación;
  - un grupo bloqueado no se mueve;
  - las esquinas y el orden del rack sobreviven a guardar y cargar.
- Limitación: el morph corre en el hilo de mensajes (gestos del usuario). No es automatizable como un solo parámetro.
- Versión **1.1.0**.

## D-039 · Verificación de la matriz y del mapa ROUTING (2026-10-07)
- Test nuevo `[matrix]`: cada una de las 12 × 16 combinaciones fuente → destino, de una en una, contra el mismo patch con la cantidad a 0. Se prueban las dos polaridades, porque un nivel que está en 0 solo se mueve hacia arriba.
  - **182 rutas cambian el sonido** (diferencia > 1 %, −40 dB).
  - **10 no hacen nada:** las fuentes por voz hacia LFO RATE. El LFO es uno para todo el instrumento, como en el original, así que su velocidad solo puede seguir a MOD WHEEL y AFTERTOUCH. El test exige que esas 10 den exactamente cero.
- La regla vive en el DSP (`augur::isMatrixRouteActive`) y la usan el motor, el test y la interfaz.
  - **MOD:** la cantidad de esas rutas aparece tachada en la matriz y lleva tooltip.
  - **ROUTING:** las dibuja punteadas en gris, con la nota "DASHED = NO EFFECT" junto al título.
  - También marca como punteadas las rutas desde LFO cuando LFO AMOUNT está en 0.
  - Las rutas repetidas (misma fuente y destino) separan sus números a lo largo de la línea.
- Captura de revisión: `augur_preset_audit --snapshot out.png 1 19` (pestaña MOD con una matriz cargada).

## D-040 · Logo de AUGUR-5 (2026-10-07)
- Misma composición que la serie: un símbolo dentro de un círculo y la palabra en tipografía ligera (como PYTHIA), con el número en color y el modelo pequeño (como MANTIS).
  - Símbolo: el *templum* (el círculo de cielo que leía el augur), la línea del horizonte, un sol poniéndose en terracota con los cortes del panel AUGURY y dos aves cruzando.
  - Se descartó el lituus (el báculo del augur) porque a tamaño de cabecera se leía como un "9".
- Palabra: `AUGUR` en Jost Light, el guion como una barra terracota y el `5` en terracota. `3340` en pizarra. Subtítulo "ANALOG MODELING · 5-VOICE POLYSYNTH".
- El logo aparece en la cabecera y en el bloque de marca de la franja inferior. El símbolo es también el icono de la app Standalone y de la carpeta VST3 en Windows (`ICON_BIG`).
- Imágenes en `docs/brand/`, regenerables con `augur_preset_audit --logo <carpeta>`:
  - logo completo sobre blanco, a 4x;
  - símbolo de 1024 px sobre papel y sobre oscuro.

## D-041 · Estado limpio después de prepare: envolventes, LFO 2, arpegiador y voces (2026-10-07)
Lo encontró el chequeo de orden de SUN ATLAS: cada preset se toca dos veces, en orden directo e inverso, y el nivel debe ser el mismo. Diferían hasta 4.7 dB. Un test nuevo (`After prepare the engine sounds exactly like a new one…`) exige ahora que un motor que ya sonó, después de `prepare`, sea **bit a bit idéntico** a uno nuevo.

| Estado | Problema | Efecto |
|---|---|---|
| **Coeficientes de las envolventes** (`envCache`) | No se invalidaban al cambiar la tasa interna con los mismos ajustes | **Bug real**: al cambiar QUALITY, o en un render offline en DIVINE, las envolventes iban al doble o a la mitad de velocidad hasta cargar otro preset. Medido: ataque de 0.5 s → 0.38 s a 2x, **0.20 s tras pasar a 4x**, 0.72 s a 1x. Corregido: 0.38 / 0.38 / 0.36 s (test `[samplerate]`) |
| Fase libre del LFO 2 (`lfo2Phase`) | No se reiniciaba | Los drones con deriva cambiaban según lo tocado antes |
| Generador del arpegiador en RANDOM | No se re-sembraba | El patrón aleatorio dependía de la historia |
| PolyLfo (`held`, `previous`, `smoothed`) | Valores viejos | SMOOTH y S&H empezaban desde el sonido anterior |
| Rampa de paneo de la voz | Arrancaba del último sonido | Diferencias de 1e-5 a 6e-4 al inicio de nota |
| Contabilidad de la voz | Orden de asignación, pitch, ruido del modulador NOISE, retardo del LFO, caché de DC del mixer | Restos de la historia de cada voz |

El comportamiento en uso no cambia: los LFO siguen siendo libres entre notas; solo `prepare` / `reset` vuelve a un estado conocido.

## D-042 · SUN ATLAS: el banco grande de AUGUR-5, 1000 presets (2026-10-08)
- Tercer atlas de la serie TONAL LAB: MOON ATLAS en PYTHIA 32, HORIZON ATLAS en MANTIS-37 y **SUN ATLAS** en AUGUR-5.
  - Mismo método que los otros dos y mismas 11 categorías: PAD 160, KEYS 95, PLUCK 100, LEAD 95, BASS 120, BRASS 60, ARP 100, SEQ 90, TEXTURE 85, DRONE 55, FX 40.
  - Las 7 familias de estilo (IDM, NEO, CINE, TECHNO, HOUSE, COLOR, HYPNO) son etiquetas internas; ningún nombre menciona artistas ni marcas.
- **Diseño para este instrumento** (`tools/pack/make_sun_atlas.py`): 87 arquetipos que usan lo propio de AUGUR.
  - Leads con sync y POLY-MOD (filter env → freq A), campanas y e-pianos por POLY-MOD (OSC B → freq A).
  - Rev 1 / Rev 3 y los modelos de filtro, unísono, DUO.
  - Matriz: deriva por LFO 2 suave, acentos de SEQ por NOTE RANDOM, wheel → cutoff en todos.
  - Arpegiador para ARP (acordes) y SEQ (una tecla sobre octavas), y el rack completo.
  - Resonancia moderada: mediana 0.15.
- **Proceso** (como la serie):
  1. 3000 candidatos.
  2. Cada uno se toca por el procesador real con `augur_preset_audit --pack`, interpretado según su papel: acordes para pads, keys y brass; semicorcheas para bajos; una línea para plucks y leads; un acorde sostenido para ARP; una tecla para SEQ. Analizador nuevo `tools/preset_audit/PackAnalysis.h`, portado de MANTIS.
  3. 4 rondas de corrección y nivel: −16 dB (los 400 ms más fuertes) con pico ≤ −1 dBFS.
  4. Puertas: no finito, silencio, DC, brillo (> 1/8 de la energía sobre 6 kHz), bajos anchos, delgados o brillantes, colas infinitas.
  5. **Nueva puerta "spiky"**: un sonido percusivo que su transitorio deja más de 4 dB bajo el nivel recibe BUS COMP rápido (0.1 ms, 10:1), luego drive de cinta. Si sigue más de 6 dB bajo, se descarta.
  6. Fuera el 6 % más brillante de cada categoría.
  7. Selección por *farthest-point* sobre la huella tímbrica sin efectos, dentro de cada categoría × familia.
- **Resultado** (`docs/pack_sun_atlas.md`):
  - Nivel: mediana −16.0 dB, pico máximo −0.9 dBFS; ninguno por encima de −15.
  - Bajo el objetivo quedan los percusivos (la ventana de 400 ms incluye los silencios entre notas): 78 a más de 3 dB, 9 a más de 4 dB.
  - Diferencias entre sonidos: mediana 1.63 al vecino más cercano de su categoría (1.0 ≈ audible).
  - **Orden**: directo vs inverso, máximo 0.02 dB. Antes de D-041 era 4.7 dB.
  - Descartados: level 175, más brillantes 151, spiky 143, DC 33, brillo 33.
- La librería de fábrica no cambia con D-041: 170 presets medidos antes y después, diferencia 0.00 dB.
- **Distribución**:
  - `packs/SUN ATLAS/<CATEGORÍA>/<nombre>.augur5` más el README.
  - Zip con `python tools/pack/build_zip.py "SUN ATLAS"` → `packs/dist/TONAL LAB - AUGUR-5 SUN ATLAS (1000 presets).zip` (937 KB).
  - Se instala con PRESETS > INSTALL PACK (.ZIP). En el navegador es la colección **SUN ATLAS**.

## D-043 · Marca TONAL LAB en AUGUR-5 (2026-10-08)
- El kit de logos de TONAL LAB (sol a medio ponerse: la mitad atardecer, la mitad noche, con las ondas del horizonte) está en el proyecto:
  - los SVG en `plugin/resources/brand/tonal_lab/`, con su LEEME;
  - los PNG a 4x en `docs/brand/tonal_lab/`.
- Para AUGUR se eligió la coloración **"brand" sobre fondo claro**:
  - el sol va del naranja al azul, como los dos acentos de AUGUR (terracota y pizarra);
  - la tinta es oscura, para el papel blanco del panel.
  - Según el kit, *dusk* (cálida) es para MANTIS y *night* (fría) para PYTHIA.
- **Dónde va**, como en MANTIS-37 y PYTHIA 32:
  - el logo horizontal en la **esquina derecha de la cabecera** (201 × 52 px, separado por una línea fina);
  - el logo apilado como placa del fabricante en el bloque derecho de la franja de interpretación;
  - en la tarjeta de SETTINGS, junto a la versión.
  - La cabecera se reordenó al formato de MANTIS: el preset a la izquierda del centro y las pestañas compactas. El navegador se abre con el nombre del preset, sin botón aparte.
- **AUGUR deja su símbolo propio** (el atardecer con gaviotas) para verse más serio. Su nombre queda solo en tipografía, como el de MANTIS: AUGUR-5 + 3340 + subtítulo.
  - El icono de la app y de la carpeta VST3 es ahora el icono de TONAL LAB del kit.
  - `--logo` exporta solo el nombre.
- Se dibuja desde el SVG embebido (`drawTonalLabLogo`), nítido a cualquier escala. Verificado en capturas a 1x y 2x.

## D-044 · AUGURY verificado de punta a punta e instalador de Windows (2026-10-15)
- **Morph verificado como lo usa el usuario** (`augur_preset_audit --check-augury-gui`): el editor real en la pestaña AUGURY, sus botones y el mouse sobre el pad.
  - Se encuentran el pad y los 4 × CAPTURE / RECALL / CLEAR y CAST THE OMEN en el árbol de componentes.
  - CAPTURE A = "Warm Horizon", CAPTURE D = "Savanna Horn Lead". En la esquina A y en la D los parámetros son **exactamente** los del sonido, y el audio también (huella tímbrica < 0.001, nivel ± 0.01 dB).
  - Recorrido A → D (t = 0, .25, .5, .75, 1): el cutoff baja de forma monótona (0.593 → 0.525) y en el centro es la media exacta. El centro suena distinto a las dos esquinas (distancia 1.66 a A y 6.41 a D): es mezcla, no conmutación. Los controles discretos siguen a la esquina más cercana; en el empate del centro gana A.
  - Todo el recorrido es finito y está por debajo de 0 dBFS.
  - Un arrastre completo = **un solo UNDO**; REDO devuelve la mezcla.
  - RECALL, OMEN (cambia el sonido y numera la semilla) y CLEAR funcionan; con una sola esquina, mover el ave no cambia nada.
  - Para esto el pad tiene un `componentID` ("augury-pad") y la herramienta de auditoría compila con `JUCE_MODAL_LOOPS_PERMITTED=1` (necesita el bucle de mensajes para el UNDO del APVTS).
- **Instalador de Windows** (`installer/win/augur5.iss`, Inno Setup 6), como el de MANTIS-37: `AUGUR-5 <versión> Setup (Windows x64).exe`.
  - Inglés y español; licencia (EULA), léeme, avisos de terceros (JUCE, VST3 SDK, fuentes OFL) y guía rápida en HTML.
  - Componentes: VST3 → `C:\Program Files\Common Files\VST3`, Standalone → `Program Files\TONAL LAB\AUGUR-5`, **SUN ATLAS** → `%APPDATA%\TONAL LAB\AUGUR-5\Presets\SUN ATLAS`.
  - Al desinstalar se borra el plug-in y se conservan los presets del usuario. El AppId (`780FC564-…`) no cambia nunca.
  - Arte (`installer/win/art/make_art.ps1`): papel claro de AUGUR, nombre en tipografía y el logo apilado de TONAL LAB; el icono es el de la app.
- **macOS**: el `.pkg` suma la opción *SUN ATLAS preset library*, que el postinstall copia a `~/Library/TONAL LAB/AUGUR-5/Presets` del usuario que instala.
- La CI construye el `.exe` (Inno Setup vía choco) junto al `.zip` y al `.pkg`.
- **Anthology Vol.1 no va en los instaladores**: es un producto aparte (D-034) y se instala con INSTALL PACK (.ZIP).

## D-045 · Calidad de sonido: filtro exacto, envolventes en escala y un solo estándar de volumen (2026-10-15)
Pregunta: ¿por qué MANTIS-37 y PYTHIA 32 "suenan mejor"? Se midió, sin cambiar el carácter del Prophet (AUGUR no copia el sonido Moog de sus hermanos; los usa como vara de medir).

**Medición** (`tools/compare/`): los plucks de los tres atlas tocados con la misma frase (8 notas, 122 BPM, velocity 100), 100 / 90 / 90 presets. Medianas:

| | AUGUR (SUN ATLAS) | MANTIS (HORIZON) | PYTHIA (MOON) |
|---|---|---|---|
| Volumen (400 ms más fuertes) | −18.2 dB | −15.7 dB | −15.0 dB |
| Cresta (pico − volumen) | 17.1 dB | 13.3 dB | 11.6 dB |
| Golpe del ataque sobre el cuerpo | 14.7 dB | 12.8 dB | 7.1 dB |
| Caída a −20 dB | 160 ms | 193 ms | 329 ms |

- **Causa principal: las envolventes de los presets.** Cada motor define el "tiempo" distinto: AUGUR = caída de 60 dB (τ = T/6.9), MANTIS = 1 % (−40 dB), PYTHIA = 10–90 % (τ = T/2.2). El generador de SUN ATLAS usó números de la serie (escala 10–90 %), así que en AUGUR todo decay/release era 3.1 veces más corto: plucks cortos, picudos y, nivelados por pico, 3 dB más bajos. Con los tiempos en escala, un pluck clásico pasa de cresta 14.6 → 11.9 dB, golpe 16.2 → 7.9 dB, caída 143 → 263 ms y +3.3 dB de volumen con el mismo pico.
- **La librería de fábrica** se había nivelado con otra medida (RMS máximo en 50 ms de un acorde): en un pluck esa ventana es el transitorio, y sus plucks quedaban a −25 dB en la escala de los packs (mediana de toda la librería −20.4 dB, rango −30 … −14).

**Motor: el filtro.** El escalera era semi-implícito (ganancias secantes del sample anterior, D-012). En el barrido de un pluck se desvía de la solución exacta de sus propias ecuaciones (Newton convergido en doble, referencia a 768 kHz):

| Caso (96 kHz) | Semi-implícito | + 1 paso de Newton | Newton completo |
|---|---|---|---|
| 110 Hz, reso 0.25 | −49.2 dB | −63.5 dB | −63.6 dB |
| 440 Hz, reso 0.70 | −23.8 dB | −41.5 dB | −41.6 dB |
| 880 Hz, reso 0.25 | −32.7 dB | −42.3 dB | −42.3 dB |

- **Cambio:** el estimado semi-implícito + **un paso de Newton** sobre las ecuaciones exactas (SIMD, float). Igual a Newton completo (±0.2 dB) en todos los casos; un paso basta porque parte del estimado, no del sample anterior. Aplica a los tres modelos de escalera (REV 3, REV 1, CASCADE).
- En un pluck resonante cambia la forma de onda en −27 dB, de 500 Hz hacia arriba (el "chirp" del barrido); en uno sin resonancia, −39 dB.
- Test nuevo: el filtro sigue la solución exacta en un barrido de pluck (3 modelos × 2 notas × 2 niveles × 2 resonancias): **−73 … −108 dB** (exigido < −60; el semi-implícito daba −24).
- **CPU** (5 voces, 48 kHz, mínimo de 3): ECO 6.3 %, GREAT 11.8 % (antes ≈ 10.5 %), DIVINE 24.7 % (antes ≈ 20.8 %).
- **D-025 revisado:** con la resonancia sobre la autooscilación, DRIVE a fondo y el corte clavado en 20 kHz, la autooscilación ahora se engancha al armónico 12 de la nota (18 820 Hz) y deja bandas laterales a −49 / −43 dB (2x / 4x). La solución convergida de las mismas ecuaciones da −35 / −32 dB: el −61 dB anterior venía del retraso del solver, que desafinaba la autooscilación (20 388 Hz). El test conserva su propósito (el bug original era −9 dB) con guarda de −36 dB.

**Envolvente SSM2050 (Rev 1/2).** Sequential describe la envolvente de los Prophet Rev 1/2 como "muy plana, casi lineal" y la del Rev 3 (CEM3310) "más curva" (Prophet-5 User's Guide). Solo el ataque está documentado como distinto: con el filtro REV 1 (SSM2040) las dos envolventes cargan hacia 3.0 (casi recta) en vez de 1.5; decay y release siguen RC. Mismo tiempo de ataque (el comparador corta en 1.0). Constante provisional; test nuevo (a mitad de tiempo: 0.55 contra 0.63 del CEM3310).

**Descartado por medición:**
- Droop de los S/H: el manual dice "hasta 1/2 mV en 7 ms" (un máximo). Bajarlo al típico no cambió el piso no armónico (−54.7 → −54.0 dB a C4): no es la causa.
- VCA con la topología del CA3280 (ganancia después de la curva): sin cambio medible en los plucks. Queda como está.
- ADAA en el DRIVE: sigue pendiente (D-024); en GREAT la peor línea con DRIVE a fondo en C7 es −44 dB.

**Herramienta:** `tools/compare/` (README): `compare_host` toca los presets de cualquier VST3 con las frases de la auditoría; `compare.py` compara librerías. `augur_preset_audit --factory-wav` y `--factory-loudness` miden la fábrica en la escala de los packs.

**Versión 1.2.0** (este cambio): el motor (filtro exacto, envolvente SSM2050) y las herramientas. Las librerías quedan para la siguiente sesión, con todo listo:
- SUN ATLAS: regenerar con `make_sun_atlas.py` (sus tiempos ya van en la escala de AUGUR).
- Fábrica: `augur_preset_audit --factory-loudness` + `tools/level_presets.py` (−16 dB en la escala de los packs, pico ≤ −1 dBFS; los drums conservan su medida).
- Anthology: `augur_preset_audit --level-pack <carpeta> --pack-scale` (lo melódico pasa a `loudness="pack"`, −16 dB).

## D-046 · Versión 1.3.0: pitch bend arriba/abajo y SYNC NOTE en los LFO (2026-10-19)
- **Pitch bend con dos rangos.** `pb_range` (ID estable) pasa a ser **BEND UP**; nuevo `pb_down` = **BEND DOWN** (0–24 semitonos). El motor usa uno u otro según el sentido de la rueda (MIDI, rueda en pantalla y automatización). En VOICE: BEND UP (ST) / BEND DOWN (ST). No se morfea en AUGURY (es un ajuste del instrumento, como `pb_range`).
- **LFO SYNC NOTE.** Hasta 1.2 el SYNC de los LFO elegía una de 16 divisiones según la posición de la perilla RATE, que seguía mostrando Hz: la división no se veía. Ahora cada LFO tiene su selector de nota (`lfo_div`, `lfo2_div`), 20 valores de 1/32T a 8/1, con puntillos y tresillos (`lfoDivisionNames`, por defecto 1/4). Con SYNC activo la perilla RATE se atenúa y el selector se ilumina (y al revés).
- **Compatibilidad** (`completeOlderSettings`, en presets de fábrica, presets de usuario y sesiones): lo guardado antes de 1.3 carga con BEND DOWN = su rango único y, si su LFO estaba sincronizado, con la división que elegía su RATE (`legacyLfoDivisionFor`).
- **Verificación:**
  - Tests: la rueda a fondo sube 2 y baja 12 semitonos exactos (±0.3 %); a 120 BPM el LFO 2 sincronizado mide 4.00 / 2.00 / 1.00 Hz con 1/8, 1/4 y 1/2 (±0.1 Hz); la conversión vieja coincide en todo el rango de RATE.
  - `augur_preset_audit --check-migration` (también en la CI): una sesión y un preset de 1.2 recuperan BEND DOWN y su división.
  - Regresión: los 170 presets de fábrica y los 5 presets de packs con LFO sincronizado miden **idéntico** antes y después (pico, volumen y huella tímbrica).

## D-047 · Versión 1.4.0: WHEEL-MOD del Prophet, ondas de LFO combinables y glide de OTA (2026-10-19)
Revisión de la configuración contra el Prophet-5 (manual de servicio y User's Guide de Sequential): lo que faltaba era la sección **WHEEL-MOD**, la forma de tocarlo (vibrato, PWM y wah con la rueda), las **ondas del LFO combinables** y el **glide** del circuito.

**LFO.** El User's Guide: "Any of these waveshapes can be enabled simultaneously"; el triángulo es bipolar y la sierra y la cuadrada solo positivas ("the square wave … natural-sounding trills").
- LFO WAVE suma las combinaciones a su lista (SAW+TRI, SAW+SQR, TRI+SQR, SAW+TRI+SQR) después de las cuatro de siempre: los índices 0–3 no cambian y suenan bit a bit igual (test).
- En el panel: SAW / TRI / SQR se encienden juntos; S&H va sola (extra de AUGUR); siempre queda una onda.
- La matriz recibe el LFO centrado y por LFO AMOUNT (ahora "MATRIX AMT"), como hasta 1.3. El WHEEL-MOD recibe las polaridades del Prophet.

**WHEEL-MOD** (manual de servicio 2-3: "The W-MOD signal … consists of pink noise or LFO output as determined by the W-MOD SOURCE MIX CV … The MOD wheel sets this mixture's output level to selected MSUMs"; Rev 4 suma INITIAL AMOUNT).
- `wm_mix` (SOURCE MIX: LFO … ruido rosa), `wm_amount` (INITIAL, por defecto 0), destinos `wm_freq_a`, `wm_freq_b`, `wm_pw_a`, `wm_pw_b`, `wm_filter` (apagados por defecto: ningún sonido existente cambia).
- Común a las cinco voces (como los master summers del Prophet); el LFO DELAY de AUGUR lo hace entrar con el LFO.
- Profundidad = INITIAL + rueda (hasta 1), suavizada 10 ms. Tono y corte con curva cuadrática (vibrato fino al principio de la rueda): a fondo ±12 semitonos y ±6 octavas; PW lineal ±0.45. **Constantes provisionales**: el manual escaneado no da las profundidades.
- Ruido rosa (`WheelModNoise`): blanco de densidad fija + tres polos a 15 / 150 / 1500 Hz; medido 0.40 rms a 48 / 96 / 192 kHz y −3 dB/oct (100–200 Hz frente a 400–800 Hz: 6 ± 2 dB).
- Panel: sub-sección WHEEL-MOD dentro de LFO (SOURCE MIX, INITIAL y los cinco destinos); ENVELOPES y AMPLIFIER se reacomodan.

**GLIDE.** Manual 2-5: el glide es un OTA que carga un condensador hacia el UNISON CV; lejos del objetivo su corriente se satura, así que la velocidad es constante, y en su rango lineal (±2 Vt ≈ 52 mV, ~0.6 semitono a 83.3 mV/semitono) se acerca de forma exponencial. Antes era RC (cualquier salto en el mismo tiempo).
- GLIDE = segundos por octava. Medido con GLIDE 0.3: una octava llega en 0.31 s y un tono entero en 0.06 s (un RC daría ~0.6 de proporción).
- Cambia los sonidos con glide: en la fábrica solo "Grey Skies Lead" (+0.4 dB en la auditoría). Los demás 169 y los presets de packs con sync miden idéntico.

**Presets** (las herramientas de D-045):
- SUN ATLAS se regenera con los tiempos de envolvente en la escala de AUGUR y, en LEAD y BRASS, la rueda es vibrato por WHEEL-MOD (FREQ A + B, triángulo 4.8–5.8 Hz) en lugar de abrir el filtro.
- Fábrica y Anthology se renivelan a −16 dB en la escala de los packs (pico ≤ −1 dBFS; los drums conservan su medida).

**Tests:** 81 (nuevos: ondas y polaridades del LFO, ruido del WHEEL-MOD por frecuencia de muestreo, destinos con INITIAL y rueda, glide de OTA).

**Volumen de un polifónico: también con acordes.** Nivelar por la frase de cada rol (notas sueltas para plucks) dejaba a los plucks de fábrica hasta +3.7 dBFS al tocarlos como acorde (la auditoría de la CI toca díadas y acordes de cuatro notas). En SUN ATLAS, 148 de 1000 pasaban de −1 dBFS. Regla nueva: lo que se toca con acordes no pasa de **−1 dBFS** como acorde (cuatro notas para PAD, KEYS, BRASS y STAB; díada para PLUCK y ARP). Solo se baja el LEVEL lo justo; leads, bajos, secuencias, drones, FX y drums siguen su frase de una nota.
- Fábrica: `augur_preset_audit > audit.txt` + `tools/level_presets.py audit.txt --headroom` (el mayor recorte, 4.8 dB). La auditoría de la CI vuelve a dar 0 presets fuera de rango.
- Packs: `augur_preset_audit --chord-headroom <carpeta>` (`--check` solo informa).

**Resultado en las librerías** (frase de pluck, la misma para los tres instrumentos; medianas):

| | SUN ATLAS 1.3 | SUN ATLAS 1.4 | Fábrica 1.4 | MANTIS | PYTHIA |
|---|---|---|---|---|---|
| Volumen | −18.2 dB | −17.8 dB | −20.6 dB | −15.7 dB | −15.0 dB |
| Pico (notas sueltas) | −1.0 dBFS | −3.3 dBFS | −4.8 dBFS | −2.0 dBFS | −3.4 dBFS |
| Cresta | 17.1 dB | 14.6 dB | 15.1 dB | 13.3 dB | 11.6 dB |
| Caída a −20 dB | 160 ms | 352 ms | 224 ms | 193 ms | 329 ms |
| Brillo inicial (roll-off 95 %) | 2.8 kHz | 3.8 kHz | 3.7 kHz | 1.8 kHz | 1.5 kHz |

- Los plucks de SUN ATLAS tienen ahora el cuerpo y la caída de PYTHIA, siguen más brillantes (el carácter del Prophet) y dejan 2 dB de margen para tocarlos como acordes; MANTIS es mono y PYTHIA usa un recortador suave a la salida: de ahí sus 2 dB de más.
- Toda la fábrica: mediana −16.0 dB (pico máximo −1.0 dBFS), la CI vuelve a 0 fuera de rango con los acordes. Anthology: mediana −16.0 dB en lo melódico; 66 de 272 sonidos de acordes bajados.
- Zips regenerados en `packs/dist`.

## D-048 · Versión definitiva, parte 1: pitch bend exacto y cambios de sonido sin clics (2026-10-21)
Orden del usuario: primero el plugin en su versión definitiva; la compatibilidad (CLAP, Linux, MPE, MTS-ESP) y los instaladores al final, con su autorización. Varias de estas mejoras las propuso la sesión de MANTIS-37 a partir de lo que midió en MANTIS 1.5; aquí se midieron en AUGUR.

**Pitch bend exacto.** `(valor − 8192) / 8192` dejaba la rueda arriba en 8191/8192 (0.15 cents cortos con 12 semitonos). `Util/MidiValues.h`: la mitad de arriba se escala por 8191 y la de abajo por 8192. 16383 da +1 exacto y 0 da −1. La rueda en pantalla usa la conversión inversa. Test: los 16 384 valores hacen ida y vuelta.

**Cambios de sonido sin clics.** Medido con `augur_preset_audit --check-preset-clicks`: un acorde sostenido mientras se cargan pads de fábrica (seis pads, cada uno cuatro veces: recargas A→A y cambios A→B), con el audio en un hilo de tiempo real como el de un host VST3 (el callback lock; silencio mientras está suspendido). Un clic: en ventanas de 1 ms, el pico de la segunda diferencia sobre el rms local, contra la mediana de los 80 ms alrededor.
- **Antes: 74 clics en 24 cambios** (el peor 157× su entorno). Los parámetros se escribían con el audio sonando, la suspensión cortaba el sonido de golpe y el calentamiento silenciaba la nota que sonaba en la voz 0.
- `changeSound()` (presets de fábrica y de usuario, sesiones del DAW, RECALL y OMEN de AUGURY):
  1. fade out de 6 ms en la salida (coseno alzado);
  2. los ajustes se escriben en silencio;
  3. calentamiento del motor; si la voz 0 tiene una nota sostenida, se calienta una copia de ella;
  4. se vacía lo que guarda la etapa posterior a las voces: colas de efectos, historia de los decimadores y bloqueo de DC;
  5. fade in de 6 ms dentro del motor, sobre el bus de voces antes de FUZZ, decimadores y efectos, para que las líneas de retardo también se llenen con el fade (con el fade en la salida, el primer eco del sonido nuevo entraba como un escalón).
- Las esperas siguen al tamaño de bloque del host, porque un bloque de 2048 muestras dura 43 ms.
- **Después: 0 clics** en recargas y cambios, en tres corridas, y las cuatro notas del acorde siguen sonando tras los 24 cambios.
- Pasos que se probaron y se descartaron por la medición:
  - pasar 8 ms del sonido nuevo por los decimadores antes del fade in: bajó de 62 a 47, no a 0;
  - el fade in en la salida: los efectos daban escalones a 35–40 ms.
- La auditoría de fábrica, los 82 tests, la migración, AUGURY (modelo y GUI) y pluginval siguen en verde.

## D-049 · Filtro de guarda de 24 kHz antes de DRIVE y del filtro (2026-10-21)
Pendiente desde D-024: el aliasing con DRIVE. Una de las dos técnicas que midió MANTIS 1.5: un Butterworth de 8.º orden a 24 kHz, a la tasa interna, en el bus de mezcla de cada voz antes de las etapas que saturan (DRIVE y la escalera). Los VCO están limpios hasta la Nyquist interna (48 kHz en GREAT), pero lo que hay entre 24 y 48 kHz se satura y vuelve plegado al rango audible. En ECO (1x) no hace falta y queda apagado.

Peor línea no armónica, nota sostenida con el filtro abierto (DRIVE 1):

| Nota | GREAT antes | GREAT ahora | DIVINE antes | DIVINE ahora |
|---|---|---|---|---|
| C4 | −62.2 dB | −73.4 dB | −68.7 dB | −73.5 dB |
| C6 | −52.3 dB | −61.3 dB | −57.3 dB | −61.5 dB |
| C7 | −46.5 dB | −55.3 dB | −51.5 dB | −55.5 dB |

- GREAT queda a la par de DIVINE. Con DRIVE, el aliasing queda por debajo del piso no armónico propio del modelo analógico (unos −52 dB en C7 sin DRIVE: drift, ruido de CV), que no depende de la calidad.
- Test de D-024 ("filtro saturado y resonante"): ECO −31.9, GREAT −61.6 y DIVINE −61.2 dB. Ahora exige GREAT y DIVINE 20 dB por debajo de ECO e iguales entre sí.
- Respuesta (test, fórmula exacta del Butterworth bilineal, ±0.01 dB): −0.06 dB a 20 kHz a 96 kHz (−0.11 a 192 kHz) y menos de −80 dB a 40 kHz.
- El ADAA en el DRIVE ya no hace falta: necesitaba logcosh en doble precisión (unos 3 puntos de CPU) por una mejora menor que la del filtro.
- CPU (5 voces, 48 kHz, mínimo de 3): ECO 5.4 %, GREAT 11.3 %, DIVINE 21.6 %, igual que antes dentro del ruido de la medición.
- El test del golpe de DC de la primera nota ("Even the first note carries no DC thump") pasó de −60.9 a −58.6 dBFS, con el filtro cerrado y a nivel completo. Ya estaba a 0.9 dB del límite y es inaudible; el límite queda en −56.5 dBFS, documentado en el test.

## D-050 · Skins: LIGHT, NEON e IMPERIAL (2026-10-22)
Se eligen en SETTINGS → SKIN. Son una preferencia del usuario, no del preset: se guarda en `<app data>/TONAL LAB/AUGUR-5/settings.xml` y la siguen todas las ventanas de AUGUR-5 abiertas, que se reconstruyen al momento. La serie lo hace así en MANTIS-37 (DUSK, NEON, TOON) y PYTHIA 32 (MOONLIGHT, NEON, DELPHI): cada instrumento tiene su skin original, un NEON con colores propios y un tercer skin temático.
- **LIGHT:** el aspecto de siempre. Las 17 páginas que no cambian (pestañas, browser, efectos, matriz) son **idénticas píxel a píxel** a las de antes (comparadas con 18 capturas de referencia); SETTINGS gana la fila SKIN.
- **NEON** (el tratamiento de la serie): vidrio azul-negro, y el borde de cada sección es un tubo de luz del color de esa sección, con el título en ese color. Colores propios de AUGUR, para no repetir el magenta y cian de MANTIS ni el lima de PYTHIA: ámbar de lámpara de sodio, turquesa, rojo eléctrico y lima. Brillan los arcos de las perillas, los LEDs y la línea del encabezado; el sol del horizonte va del ámbar al rojo.
- **IMPERIAL** (el tercero, temático): el augur era un sacerdote romano y su toga, la *trabea*, llevaba púrpura de Tiro.
  - Laca color vino casi negra, con brillo en el borde superior de cada sección.
  - Filetes dorados dobles con esquinas biseladas Art Déco, y un rombo dorado bajo cada título.
  - En el escritorio, un guilloché de rayos de sol, como la esfera de un reloj fino, que nace del sol del horizonte; el sol tiene rayos finos.
  - Perillas de laca con bisel de oro y teclado de marfil y ébano.
  - Acentos de oro, jade, platino, cuarzo rosa y cobre.
  - No choca con DELPHI (mármol blanco) ni con ningún NEON.
- **Implementación:**
  - Todo color sale de `gui/Theme.h` (57 tokens). La tabla de `Theme.cpp` tiene los tres valores de cada token lado a lado, así ninguno queda sin definir en un skin.
  - `style::` reúne lo que no es color: logos para fondo oscuro, brillo, dorado y fuerza de la sombra.
  - Al cambiar de skin, cada editor abierto se reconstruye (`MessageManager::callAsync` + `SafePointer`) y conserva su pestaña y el panel abierto.
  - Los logos TONAL LAB para fondo oscuro ya estaban en el kit de marca y se añadieron a `AugurBinary`.
- **Pruebas:**
  - `augur_preset_audit --check-skins`, con dos editores abiertos y los botones de SETTINGS pulsados como un usuario:
    - las dos ventanas cambian de skin y conservan pestaña y panel;
    - la elección queda guardada;
    - al volver a LIGHT las dos ventanas pintan exactamente lo mismo que antes (0 píxeles distintos fuera del horizonte, que está animado);
    - al final deja el archivo del usuario como estaba.
  - `--snapshot out.png escala pestaña [skin]` toma capturas en cualquier skin sin tocar la preferencia.
- 83 tests y pluginval en verde.
- Capturas: `docs/skins/` (MAIN en los tres skins, ARP en IMPERIAL, MOD en NEON y un detalle de IMPERIAL a 2x).

## D-051 · Afinación a la resolución del DAC del Prophet: se queda como está (2026-10-22)
Medido con edad 0: error de afinación de hasta ±1.3 cents entre notas. Viene de la rutina TUNE del Prophet-5, modelada tal cual:
- el DAC de afinación tiene una resolución de 1/128 de semitono (0.78 cents);
- la búsqueda redondea hacia arriba, así que cada nota puede quedar hasta un paso alta;
- las octavas C0–C2 se extrapolan, no se miden.

**Decisión:** no se corrige. Es parte del carácter del instrumento real, y ±1.3 cents queda por debajo de los 3–5 cents que se suelen citar como umbral para distinguir dos notas sucesivas. Si alguien pide afinación exacta, se puede añadir más adelante como opción, sin cambiar el valor por defecto.

## D-052 · CPU medida con la máquina en reposo (2026-10-22)
`augur_render --bench 10 --voices 5 --sr 48000`, tres corridas por calidad (la medición es de tiempo de reloj, por eso se repitió con la máquina sin carga; las tres corridas difieren menos de 0.1 punto):

| Calidad | Sobremuestreo | CPU de un núcleo |
|---|---|---|
| ECO | 1x | 5.0 % |
| GREAT | 2x | 10.4 % |
| DIVINE | 4x | 20.0 % |

- ECO cumple el objetivo de CLAUDE.md (menos del 5 % con 5 voces a 48 kHz), justo en el límite.
- GREAT y DIVINE escalan exactamente con su sobremuestreo: el costo por muestra interna es el mismo en los tres modos.
- Las cifras anteriores (5.4 / 11.3 / 21.6 %, D-049) eran más altas por la carga de la máquina, no por el código.
- Para bajar más habría que procesar las voces en paralelo con SIMD. Es un cambio de arquitectura que queda como opción para después.


## D-053 · IMPERIAL se trababa: el guilloché se dibujaba en cada refresco (2026-10-23)
El usuario notó que AUGUR "se traba" en IMPERIAL. Medido con `augur_preset_audit --paint-bench [escala]`, que mide cuánto tarda en pintarse el editor en cada skin: la ventana entera y los pequeños refrescos que el temporizador de 30 Hz hace todo el tiempo (una perilla, las ruedas y LEDs, el horizonte).
- **Causa:** el guilloché de IMPERIAL (240 rayos y unos 70 anillos que cruzan la ventana) se volvía a trazar en cada refresco, aunque solo cambiara una perilla. Repintar una perilla costaba **289 ms**, contra 7 ms en LIGHT y NEON: unas 40 veces más.
- **Corrección:**
  - El guilloché se dibuja **una vez** en una máscara de un canal, a la densidad de píxeles de la pantalla, y luego solo se copia.
  - La máscara se dibuja con el renderizador de software (8 veces más rápido que Direct2D para cientos de figuras finas: 20 contra 185 ms) y se guarda como imagen nativa, para que la tarjeta gráfica la conserve. Si se guarda como imagen de software, JUCE la vuelve a subir a la GPU en cada dibujo.
  - Rayos y anillos se rellenan como figuras en lugar de trazarse como líneas, y solo llegan hasta la esquina más lejana.
  - La máscara se rehace solo cuando cambia la densidad de píxeles en pasos de 1/8, así que al redimensionar la ventana se rehace pocas veces.
  - Para los tres skins: una página vuelve a dibujar sus tarjetas en cada refresco; ahora se salta las que quedan fuera de la zona que se repinta.
- **Después** (repintar una perilla):

| Ventana | LIGHT | NEON | IMPERIAL antes | IMPERIAL ahora |
|---|---|---|---|---|
| 100 % | 7.2 ms | 7.2 ms | 289 ms | 7.4 ms |
| 200 % | 16.0 ms | 18.7 ms | — | 15.9 ms |

  - El primer pintado al pasar a IMPERIAL, que construye la máscara, tarda 108 ms a 100 %, contra 95 ms de LIGHT.
  - Las cifras de la prueba incluyen unos 5 ms fijos de crear el contexto gráfico en cada medición.
- **Comprobaciones:**
  - LIGHT y NEON quedan idénticos píxel a píxel a las capturas de `docs/skins/`.
  - En IMPERIAL el guilloché varía hasta 7/255, por el cambio de renderizador; las capturas se actualizaron.
  - `--check-skins` ignora diferencias de hasta 12/255 por canal: después de dibujar la máscara de IMPERIAL, Direct2D redondea distinto un píxel del borde de una curva gris (7/255). Un color pegado de otro skin cambiaría miles de píxeles por mucho más.

## D-054 · Versión 1.5.0, la definitiva (2026-10-26)
Incluye D-048 a D-053: pitch bend exacto, cambios de sonido sin clics, filtro de guarda antes de DRIVE, skins LIGHT / NEON / IMPERIAL y el pintado eficiente de IMPERIAL.
- **Packs.** El filtro de guarda cambia un poco los picos de los sonidos con DRIVE. Con `--chord-headroom`, que baja solo lo que se pasa más 0.05 dB y vuelve a medir:
  - SUN ATLAS: 18 de 600 sonidos de acordes bajaron entre 0.3 y 0.9 dB;
  - Anthology Vol.1: 8 de 272;
  - ninguno queda por encima de −1 dBFS tocado como acorde;
  - zips regenerados en `packs/dist`.
- **Recurso de versión de Windows.** Las propiedades de archivo del VST3 y de la aplicación decían 1.1.0 desde la 1.1: JUCE genera `*_resources.rc` una vez y no lo regenera al cambiar `project(VERSION)`. El código sí tenía la versión correcta (`JucePlugin_VersionString`). Al subir de versión hay que borrar `build/<preset>/plugin/*_artefacts/JuceLibraryCode/*_resources.rc`. La CI compila desde cero y no tiene el problema.
- **Comprobaciones:**
  - 83 tests y pluginval estricto; desde D-055, pluginval también termina solo (28 s);
  - auditoría de fábrica: 170 sonidos, 0 fuera de rango;
  - `--check-migration` y `--check-skins`;
  - `--check-preset-clicks`: 0 clics, las 4 notas siguen sonando.
- **CPU** (`augur_render --bench 10 --voices 5 --sr 48000`, tres corridas, 2026-10-27): ECO 5.3 %, GREAT 11.0 %, DIVINE 21.3 %. El DSP no cambió desde D-052 (5.0 / 10.4 / 20.0 %). La diferencia viene de la carga de la máquina, que estaba entre 14 y 26 % durante la medición.

## D-055 · pluginval se colgaba al cerrar: la máscara de IMPERIAL vivía más que JUCE (2026-10-27)
pluginval pasaba todas las pruebas de la 1.5.0, pero el proceso no terminaba: se quedaba gastando un núcleo entero.
- **Causa:** la máscara del guilloché (D-053) se guardaba en una variable `static`. Es una imagen nativa de Direct2D, y se liberaba al final del proceso, cuando JUCE ya había apagado Direct2D. Esa liberación tardía colgaba el proceso. En un DAW podía pasar lo mismo al descargar el plugin o cerrar el proyecto.
- **Corrección:** la máscara pertenece a cada ventana del plugin (`DeskPatternCache`, miembro del editor) y se libera con ella, mientras JUCE sigue vivo. Cada ventana abierta dibuja su propia máscara una vez.
- **Comprobaciones:**
  - IMPERIAL sigue igual de rápido: repintar una perilla tarda 6.7 ms, contra 5.6 ms en LIGHT;
  - `--check-skins` pasa.

## D-056 · AUSPICE: librería de melodic & progressive house (2026-10-27)
155 sonidos escritos uno por uno, cada uno con su receta y su nombre: BASS 20, ARP 15, PLUCK 15, LEAD 15, PAD 15, KEYS 15, BRASS 15, TEXTURE 15, DRONE 15, FX 15. Generador `tools/pack/make_auspice.py`; resultado `packs/AUSPICE`; zip en `packs/dist`; mediciones en `docs/pack_auspice.md`. No entra en los instaladores (lo pidió el usuario).
- **Bajos, medidos** con `tools/pack/bass_metrics.py` sobre el patrón rodante en A1 (medianas):

| | SUB 30–90 Hz | BODY 90–300 | BITE 300–2k | SMALL > 150 | PUNCH | EVEN |
|---|---|---|---|---|---|---|
| SUN ATLAS (120) | 66 % | 25 % | 3 % | 14 % | 6.9 dB | 3.7 dB |
| AUSPICE (20) | 50 % | 37 % | 11 % | 23 % | 8.0 dB | 1.3 dB |

  - Todos mono (estéreo bajo 150 Hz 0.002) y con el fundamental en la nota tocada; de E1 a G2 el nivel cambia 1.4 dB como máximo.
- **Lo que enseñó la medición:**
  - Una saw sin filtro en A1 tiene 61 % de SUB y 24 % de SMALL: con saws al tono de la nota, el SUB no baja de ahí aunque se abra el filtro. El cuerpo y la mordida vienen de una capa una octava arriba o de saturar. La meta de SMALL bajó de 25 a 18 %: 25 % pedía bajos más brillantes que una saw abierta, finos y no gordos.
  - El DRIVE del rack va después del bloqueador de DC del motor: TUBE y DIODE, asimétricos, dejan DC en un bajo; TAPE deja ~2 s de cola de ruido. En los bajos la saturación va en el mixer, antes del filtro.
  - El PUNCH lo da el VCA (que caiga del pico a un sustain menor), no el envolvente del filtro.
  - Un compresor rápido con mucho makeup no doma el pico de un stab: tras un silencio el detector arranca descargado y los primeros milisegundos pasan con todo el makeup (+8.5 dB en el primer acorde de Sunday Stab). En los stabs de acordes el nivel se resolvió con sustain y decay, sin compresor.
  - La huella tímbrica empieza en 60 Hz: no ve el fundamental de un bajo en A1. Gemelos: cada sonido a ≥ 1.5 de su vecino más cercano; en BASS ≥ 1.1 (todos tocan el mismo patrón mono). Mediana de la librería 2.80; en SUN ATLAS, el 10 % de los bajos queda bajo 0.55.
- **Comprobaciones:**
  - nivel −17.0 … −15.9 dB (mediana −16.0), picos ≤ −0.9 dBFS;
  - los 87 sonidos de acordes no pasan de −1 dBFS tocados como acorde (`--chord-headroom --check`);
  - la librería en orden inverso: 0.00 dB de diferencia;
  - nombres únicos, sin marcas ni artistas, ninguno repetido de SUN ATLAS ni de Anthology.

## D-057 · El grave en fase en los extras; fallos del rack (2026-11-06)
Origen: `TAREA_MEJORAS_DESDE_MANTIS/TAREA.md`, medido desde MANTIS-37. Condiciones del usuario: la voz del Prophet no se toca (VCO, mixer, filtro, envolventes, poly-mod), solo los extras; por encima de 150 Hz el sonido no debe cambiar; "si no conviene, mejorar AUGUR"; "mantener la idea de la reconstrucción y mejora del Prophet".
- **El problema** (banco `probe` de la tarea, banda 20–120 Hz): CHORUS ENSEMBLE con correlación 0.41 (−1.6 dB al sumar a mono), DIMENSION 0.59, PHASER 0.80, UNISON ×5 con VOICE SPREAD 1 0.47 (−1.4 dB); DELAY y TAPE ECHO desequilibraban el grave 2.5 dB. En los 1811 presets (fábrica, SUN ATLAS, Anthology, AUSPICE), 19 en contrafase real: correlación negativa o una pérdida en mono mayor que los 3 dB de la ley de paneo, hasta −6.1 dB.
- **Lo que se hizo** (`dsp/Util/Lr4.h`: paso alto Linkwitz-Riley de 4.º orden a `stereoBassHz` = 150 Hz, aplicado al lado; el centro pasa intacto muestra a muestra):
  - **CHORUS, DELAY, TAPE ECHO (y su muelle), REVERB, SPRING:** el lado de su wet pierde el grave; el grave del wet sale al centro, su estéreo sigue arriba y el seco no se toca. Con MIX 0, la entrada exacta.
  - **UNISON y DUO:** el mismo paso alto en el lado del bus de voces, alineado con el PAN global (un sonido paneado a propósito conserva su grave donde está), con fundido de 20 ms al cambiar de modo. Tras un reinicio o un cambio de sonido arranca con el estado del sonido actual (una versión que heredaba el del anterior hizo fallar `--check-augury-gui`: corregido).
  - **POLY, PHASER y FLANGER quedan como estaban.** Cada voz POLY es una fuente mono paneada en fase (correlación 1.00); el phaser y el flanger procesan cada canal por separado, con las voces paneadas dentro, y su grave pierde como mucho 0.84 dB en mono.
- **Lo que se probó y se descartó** (medido sobre las unidades reales y en el A/B de todos los presets):
  - La receta de MANTIS, (x − hp(x)) + E(hp(x)): x − hp(x) no es grave (+2.5 dB a 300 Hz). Cambiaba el chorus 2–4 dB en 250 Hz–1 kHz (394 presets movidos de nivel) y rellenaba las muescas del phaser por debajo de 2 kHz.
  - Un divisor LR4 completo (pasa-bajos + E(pasa-altos)): el seco pasaba por un pasa-todo, giraba la fase de los armónicos graves de la sierra y subía los picos hasta 4.7 dB en acordes de plucks. Contra la forma de onda del instrumento.
  - El paso alto en el lado para las voces POLY y para el phaser: giraba la fase del lado hasta ~1 kHz y casi borraba el paneo de una voz en C4 (+4.2 → +1.0 dB de balance); en los 141 presets con phaser cambiaba 2 dB por canal en 315–630 Hz.
  - El divisor en el wet de delay, eco y reverb: su pasa-todo cambiaba cómo se suman ecos y cola con una nota sostenida (574 presets movidos, uno +5.9 dB).
- **Medido después** (A/B de los 1811 presets; `tools/pack/stereo_ab.py`):
  - `probe`: CHORUS (todos los modos), DELAY, TAPE ECHO, REVERB y SPRING con correlación 1.00 y 0.00 dB en mono; UNISON ×5 con SPREAD 1, de 0.47 a 1.00. PHASER y FLANGER, como antes.
  - Contrafase real: de 19 a 8; peor pérdida en mono, de −6.1 a −4.3 dB. Las que quedan son voces POLY casi en un extremo (SPREAD 0.75–0.9) bajo un chorus o un phaser: el peine propio del efecto en el grave contra una voz paneada.
  - Por encima del grave, cambio por canal en tercios de octava (mediana / 95 %, en 315–630 Hz): presets sin efectos 0.00 / 0.03 dB (idénticos); solo chorus 0.30 / 2.1; solo delay 0.20 / 1.2; solo reverb 0.89 / 3.0; solo eco 1.15 / 3.3. En reverb y eco es el reparto L↔R del wet (su lado gira de fase); su nivel no se mueve (mediana 0.01–0.04 dB).
- **Sub-oscilador** (revisado; ahora con test): cambia exactamente en los resets del OSC A, 125 resets por nota, tres notas, una y dos octavas abajo, sin un cambio fuera de lugar.
- **Fallos del rack encontrados y corregidos:**
  - DRIVE dejaba DC (TUBE; DIODE y FOLD con BIAS; TAPE sin polarizar): el código decía "DC removed later" y no se quitaba en ningún lado. Ahora el condensador de salida, a 5 Hz: DC a −240 dB.
  - DRIVE CRUSH con MIX parcial: su seco iba retrasado 52.5 muestras (la latencia de los modelos sobremuestreados, que CRUSH no usa): un filtro peine (muescas en 457 Hz, 1371 Hz…) que restaba 2–4 dB a 53 presets.
  - DELAY sin suavizado de MIX y FEEDBACK (zipper al automatizarlos): ahora 20 ms. También se suavizan el SPRING del eco, el PREDELAY del reverb (saltaba la lectura: un clic), su LOW CUT, BASS y TREBLE del eco, el SPREAD de phaser y flanger y el TONE del chorus.
  - Un NaN o un infinito ya no entra al rack; si una unidad lo produjera, el rack se limpia en vez de dejarlo circulando en ecos y colas.
- **Re-nivelado** (`tools/pack/relevel_moved.py`):
  - los 181 presets de los packs que se movieron más de 0.3 dB vuelven a su nivel exacto (casi todos con CRUSH, que ahora suena entero); los 85 que subieron quedan con picos por debajo de −1.28 dBFS;
  - fábrica: Afterglow Pad −3.5 → −3.1 y Melancholia Fuzz Pad 2.2 → 1.8. Deep Space Drone queda +0.4 dB, más cerca de −16 dB (estaba por debajo con LEVEL al máximo);
  - headroom de acordes: 9 de SUN ATLAS, 8 de Anthology y 1 de AUSPICE bajan lo justo para no pasar de −1 dBFS;
  - resultado: solo 15 presets quedan a más de 0.3 dB de su nivel anterior (esos 18 bajados y Deep Space Drone).
- **CPU:** sin cambio medible (`augur_render --bench`, el DSP anterior y el nuevo medidos alternados: ECO 5.5–5.9 / 5.6–6.1 %, GREAT 11.5–12.2 / 11.8–12.5 %, DIVINE 21.8–23.5 / 22.2–22.8 %; la máquina estaba más cargada que en D-052).
- **Comprobaciones:** 93 tests (10 nuevos en `tests/test_bass_phase.cpp`; el del ping-pong mide ahora por encima del corte), pluginval estricto, auditoría de fábrica, `--check-migration`, `--check-augury`, `--check-augury-gui`, `--check-skins`, `--check-preset-clicks` y `--chord-headroom --check` en los tres packs.
- **Herramientas nuevas:** `augur_preset_audit --stereo-report`, `tools/pack/stereo_ab.py`, `tools/pack/relevel_moved.py`.
- **No hecho:** el §5 de la tarea (ajustar etapas a grabaciones del original) espera una grabación libre del instrumento; el WAV de la raíz del repositorio es de otro sintetizador. La versión la decide el usuario: los instaladores 1.5.0 no lo incluyen.

## D-058 · AUGURY revisado: el morph ya no corta notas, OMEN ya no enmudece, y los presets guardan su escena (2026-11-09)
Pedido del usuario: "revisa augury y pónselo a unos 10 presets para saber cómo suena con el augury". El motor no cambia: todo es AUGURY (`plugin/AuguryModel.*`), el formato del preset y herramientas.
- **El morph cortaba las notas sostenidas** (lo que el usuario describía como "pierdo el sonido"):
  - El vuelo también movía VOICES, UNISON, POLY/DUO, ARP y LATCH, que siguen a la esquina más cercana. Al cruzar la mitad, `SynthEngine::syncMode()` soltaba todas las voces (y con ARP olvidaba las teclas pisadas).
  - Medido (`--check-augury-gui`, acorde sostenido de A = pad POLY a C = lead UNISON en 2 s): el acorde a −17 dB caía a −68 dB al pasar la mitad.
  - **Corrección:** esos cinco controles no se vuelan (`AuguryModel::isVoiceStructure`); quedan como se tocaban. RECALL sí los aplica (un sonido nuevo entero, con su fundido).
  - Después: el acorde sigue sonando todo el vuelo (lo más bajo, −21 dB, por el sonido de C, no por un corte). La prueba de la interfaz usa ahora un D POLY ("Brass Section") para comparar esquinas exactas.
- **OMEN repetido podía dejar el sonido casi mudo:**
  - Medido: 20 OMEN seguidos al 100 % sobre uno de cada 8 sonidos de fábrica (22 sonidos, 440 OMEN). 30 quedaban más de 24 dB por debajo del original, hasta −89.6 dB (Hollow Sync Lead, −105 dB).
  - Un diagnóstico nuevo devuelve cada parámetro a su valor original, de uno en uno, y ordena los culpables (`AUGUR_OMEN_DIAG=1 augur_preset_audit --check-augury`; `AUGUR_OMEN_ONLY="<sonido>"` para uno solo). Culpables:
    - el HPF subiendo hasta 2 kHz;
    - la envolvente del filtro invertida hasta −100 % con el cutoff abajo;
    - ruteos de la matriz que cambiaban de destino (el que abría el filtro se iba a otro lado) o que se activaban desde 0;
    - el modo del filtro cambiando a HP o BP en bajos;
    - OSC B pasando a LO FREQ;
    - ataques de 1.2 s en arps y plucks;
    - el sustain al 15 % en pads.
  - **Guardas nuevas.** La regla es "no peor de lo que el sonido estaba": lo que el sonido ya tenía, lo conserva.
    - OMEN no cambia el patch de la matriz (orígenes, destinos, ranuras vacías), ni FILTER MODE, ni OSC B LO FREQ y KBD.
    - La envolvente invertida baja el cutoff como mucho a 180 Hz en su pico (7 octavas con ENV AMT −1). El HPF queda una octava por debajo de ese punto, y por debajo de 400 Hz salvo que ya estuviera más arriba.
    - Las rutas de la matriz hacia el cutoff y los niveles no tiran más abajo que antes.
    - Un sonido percusivo (ataque ≤ 30 ms) sigue percusivo; un sonido sostenido conserva al menos 40 % de sustain.
    - En BP, el centro se mueve como mucho una octava por OMEN, entre 300 Hz y 2.5 kHz, y la velocidad no lo empuja más del 30 %.
    - Un grupo bloqueado no se mueve, ni siquiera por una guarda.
  - Un detalle encontrado al medir: un ataque dejado en 30 ms se leía de vuelta como 30.0001 ms y la guarda percusiva ya no lo reconocía. La comparación tiene margen.
  - Después: **0 de 440** más de 24 dB abajo; la peor caída, 23.1 dB (Velvet Horizon, un pad en BP), audible.
- **Los presets guardan su escena AUGURY:**
  - Un preset de usuario lleva un hijo `<AUGURY>` (esquinas, nombres, posición del ave) si hay alguna esquina llena.
  - Cargar un preset con escena reemplaza las esquinas; uno sin escena las deja como están (se sigue pudiendo capturar de un preset tras otro).
  - `formatVersion` sigue en 1: las versiones anteriores leen solo PARAMS y cargan el sonido de la esquina A.
  - La pestaña AUGURY se entera sola: el modelo cuenta sus cambios (`getRevision`) y la página se refresca al verlo.
- **AUGURY Scenes** (`packs/AUGURY Scenes`, 10 presets; `tools/pack/make_augury_scenes.py`; zip en `packs/dist`):
  - Diez sonidos de AUSPICE, uno por categoría: Golden Hour Strings, Augury Rubber, Herald of Dawn, Harbor Lights, Warm Poly Keys, Copper Anthem, Silver Augury, Fifth of Dusk, Phase Wind y White Horizon.
  - La esquina A es el sonido de AUSPICE, idéntico (0.000 dB en todas las bandas, `--stereo-report`). B, C y D son variaciones con nombre (p. ej. Bloom / Night / Pulse).
  - Entre esquinas solo cambian controles continuos: un interruptor que salta a mitad de vuelo es un salto, no un morph. Si una esquina necesita una ruta que A no usa, A la lleva con cantidad 0.
  - `augur_preset_audit --augury-scene` arma cada preset con el plugin real, nivela B, C y D contra A (sus frases; los sonidos sostenidos, ya asentados tras 12 s) y deja sus picos bajo −1.5 dBFS.
  - `--augury-flight` toca la escena mientras el ave recorre A → B → D → C → centro y la compara con el sonido A sostenido lo mismo. En cada parada, a menos de 1.8 dB de A; picos a −0.7 dBFS como máximo. Los WAV quedan en `build/augury_wav`.
  - Eclipse se cambió por Fifth of Dusk: su phaser a 0.04 Hz hacía que el nivel dependiera del punto del barrido (−4.9 dB en una esquina).
- **Comprobaciones:** 93 tests, `--check-augury` (con la escena en un preset y los 440 OMEN), `--check-augury-gui` (acorde sostenido en vuelo; la pestaña muestra la escena de un preset cargado), `--check-migration`, `--check-skins`, `--check-preset-clicks`, auditoría de fábrica y pluginval estricto.
- La guía (`installer/win/guide.html`) explica qué no se vuela y que los presets guardan la escena. La versión la decide el usuario: los instaladores 1.5.0 no incluyen esto.

## D-059 · Versión 1.6.0: AUGURY automatizable, CPU medida por piezas e icono blanco (2026-11-09)
Pedido del usuario: "CPU" y "AUGURY automatizable"; "compila la nueva versión para Windows y Mac con todo en el escritorio y quita lo viejo"; el logo blanco. Eligió el símbolo AUGUR blanco y la versión 1.6.0.
- **MORPH X / MORPH Y** (`morph_x`, `morph_y`; IDs nuevos con version hint 2, al final del layout):
  - Son la posición del ave: automatizables y asignables a un control MIDI desde el DAW. Son ajustes del instrumento, como MASTER: un preset no los cambia. La escena AUGURY de un preset trae su propia posición.
  - **Hilo de audio:** si X/Y cambiaron y los parámetros aún no tienen esa mezcla, `AuguryModel::audioOverride()` la calcula en ese mismo bloque y `ParameterBinding::fill` la pone sobre los valores (cada parámetro pasa por una copia por bloque). Sin reservas de memoria; las esquinas se leen de una copia con `SpinLock` que el audio solo intenta tomar (si está ocupada, suena la mezcla anterior un bloque más). Funciona en exportación offline, sin hilo de mensajes.
  - **Hilo de mensajes:** `mirror()` a 10 Hz escribe la mezcla en los parámetros, sin gesto (el host movió el ave). Desde ahí suenan los parámetros: un control girado después se oye.
  - **Arrastrar el ave** escribe la mezcla y X/Y en un solo gesto (un UNDO), como antes.
  - **Sin mezcla:** UNDO/REDO (`Augur5Processor::undo/redo`), presets, sesiones, RECALL y OMEN (`changeSound`) mueven el ave con su propio sonido (`ScopedNoMorph`). Las sesiones 1.5 ponen el ave donde la tenía su escena.
  - **Medido** (`--check-augury`):
    - dos instancias vuelan de A a D con un acorde: una arrastrando, otra con automatización y sin hilo de mensajes;
    - idénticas al bit hasta que el ave se mueve; durante el vuelo, nivel a 0.021 dB y brillo a 6.8 cents en ventanas de 50 ms;
    - muestra a muestra se desfasan poco a poco: el arrastre escribe en escalones de 1e-5 y la automatización toca la mezcla exacta; con el espejo antes de cada bloque, las dos son idénticas al bit;
    - además: el espejo deja los mismos parámetros que el arrastre; un control girado después se oye; un preset con el ave fuera del centro suena como el preset; una sesión guardada a mitad de vuelo reabre con su sonido y su ave.
- **CPU, medida por piezas:**
  - Un perfilador por muestreo hecho para esto: un hilo suspende el motor miles de veces por segundo y resuelve la línea con el PDB (322 870 muestras). Con 5 voces en ECO:
    - parte delantera de la voz (CV, matriz, mezcla), 18 %;
    - filtro (ya SIMD), 14 %;
    - osciladores, 15 %;
    - `fastmath::exp2` 10 % y `fastmath::tanh` 7 %, **sin integrar** aunque se llaman en cada muestra;
    - drift de las 16 voces, 4 %; envolventes, 3.5 %.
  - **Hecho:**
    - las funciones por muestra se integran siempre (`AUGUR_INLINE`); `ota::norm` sin `static` local;
    - cada voz calcula su parte delantera de corrido para el segmento, en búferes por carril que el filtro SIMD lee directo.
  - **Resultado:** 30 renders idénticos byte a byte (5 sonidos × 3 calidades × 2 sample rates). Ciclos de CPU del hilo (`QueryThreadCycleTime`, la máquina estaba al 88 % de carga por otros procesos): entre 2 y 7 % menos, unos 4 % de media. LTO no se distingue del ruido y no se activó.
  - **Lo que no se hizo:** vectorizar el oscilador entre voces. Sus eventos caen en instantes exactos dentro de cada muestra, con ramas por voz; reescribirlo arriesga la forma de onda del Prophet. El filtro ya usaba SIMD por grupos de 4 voces, así que la ganancia grande que se había estimado no estaba disponible sin tocar el VCO.
- **Icono:** vuelve el símbolo AUGUR sobre papel blanco de D-040 (`plugin/resources/brand/augur5-app-icon.png`, de `4e0664f`). Es el icono de la app, de la carpeta VST3 (`ICON_BIG`) y del instalador de Windows (`icon.ico`, `wizard_small`). La marca TONAL LAB sigue en el panel y en el instalador.
- **Comprobaciones:** 93 tests, renders idénticos, `--check-augury`, `--check-augury-gui`, `--check-migration`, `--check-skins`, `--check-preset-clicks`, auditoría de fábrica, headroom de acordes en los tres packs y pluginval estricto.
- Notas de la versión: `docs/release_notes_1.6.0.md`.

## D-060 · SPREAD centrado: el estéreo de las voces POLY ya no salta de lado (2026-11-12)
Pedido del usuario: "a veces se panea de un lado y después del otro, bastante evidente, como 2 o 3 dB… ¿habrá una forma de que no haya tanto juego en el paneo?". Eligió **centro estable** y un interruptor para volver al paneo clásico, con los proyectos viejos sonando igual.
- **La causa, medida:** con VOICE SPREAD cada voz POLY tiene un lugar fijo (voz 1 a la izquierda … voz 5 a la derecha) y el asignador rota entre voces. Una nota cae en la siguiente voz y una tríada en tres voces seguidas, así que la imagen se carga a un lado y luego al otro.
  - Notas sueltas, de una a otra: 8.7 dB de vaivén con SPREAD 0.3 (el valor inicial), 19.8 dB con 0.6, 37.7 dB con 0.85.
  - Tríadas largas, de un acorde a otro: 4.3 / 8.2 / 10.8 / 11.8 dB con SPREAD 0.3 / 0.6 / 0.85 / 1.
  - Casi todos los presets POLY de los packs usan SPREAD ≥ 0.3 (mediana 0.6–0.8): SUN ATLAS 749 de 785, Anthology 328 de 328, AUSPICE 120 de 120.
- **Modelo (CENTRED):** cada voz conserva su lugar respecto de las demás y el conjunto se desplaza para que la energía quede equilibrada donde PAN pone el instrumento.
  - Con la ley de potencia constante, una voz en x reparte L − R = −sin(xπ/2). El desplazamiento d resuelve Σ w·sin((P + q + d)π/2) = Σ w·sin(Pπ/2) en forma cerrada (con PAN 0, d = −(2/π)·atan2(Σ w sin(qπ/2), Σ w cos(qπ/2))). Si una voz toca un borde, una búsqueda de Newton con salvaguarda termina el cálculo; la función es monótona.
  - El peso de cada voz es su nivel de envolvente de amplitud (a tope mientras sube: una nota recién empezada pesa lo que va a sonar) por su ganancia de velocity. No se usa la salida medida: el batido entre osciladores movería toda la imagen al ritmo del batido.
  - Una nota que empieza desde silencio (o por debajo de −20 dB) toma su lugar centrado al instante; las que ya suenan se deslizan hacia el nuevo centro con 30 ms. No hay saltos.
  - Solo en POLY. UNISON, DUO y una voz ya son simétricos y quedan idénticos al bit.
  - El cálculo es por bloque de control (32 muestras), sin reservas de memoria: unas decenas de senos por bloque. CPU (ECO, 5 voces, 48 kHz, tres rondas alternadas con la máquina cargada): BY VOICE 5.29–5.46 %, CENTRED 5.15–5.51 %; no se distingue del ruido. `augur_render --set spread_mode=0|1`.
- **Parámetro `spread_mode`** (CENTRED / BY VOICE; ID nuevo con version hint 3, al final del layout). Interruptor **BY VOICE** bajo PAN, con la leyenda SPREAD.
  - Presets (no lo traen) e instancias nuevas: CENTRED. Sesiones guardadas sin él: BY VOICE, así que suenan como antes. Una sesión nueva guarda lo que tenga.
  - No se vuela en AUGURY ni lo toca OMEN: una escena de 1.6 no lo trae y, si se volara, pasaría un proyecto viejo a CENTRED.
- **Medido** (`tests/test_spread.cpp`, 48 kHz; el balance es L/R en dB):

| SPREAD | Notas sueltas BY VOICE → CENTRED | Tríadas BY VOICE → CENTRED | Lado/centro de las tríadas BY VOICE / CENTRED |
|---|---|---|---|
| 0.3 | 8.7 → 0.00001 dB | 4.3 → 0.33 dB | −16.3 / −17.9 dB |
| 0.6 | 19.8 → 0.00001 dB | 8.2 → 0.62 dB | −10.0 / −11.7 dB |
| 0.85 | 37.7 → 0.00001 dB | 10.8 → 0.74 dB | −6.8 / −8.8 dB |
| 1 | 150 → 0.00001 dB | 11.8 → 0.75 dB | −5.2 / −7.8 dB |

  - El lado que BY VOICE tiene de más es la propia inclinación de la imagen; la separación entre las voces de un acorde es la misma.
  - Con PAN 0.5, cada nota suelta queda exactamente donde PAN pone una fuente (−7.7 dB).
  - Lo que queda en acordes cortos (±1 dB en ventanas de 0.5 s) son armónicos que coinciden entre notas del acorde y suman en fase con distinto paneo; pasa igual en BY VOICE y se promedia en ventanas largas.
  - En 8 presets reales (AUSPICE, SUN ATLAS; SPREAD 0.5–0.85), sin efectos: desequilibrio p95 en ventanas de 100 ms de 3.8–10.2 dB (BY VOICE) a 0.0–1.3 dB (CENTRED). Con sus efectos queda el movimiento propio de la reverb, el chorus o el phaser con SPREAD (2.6–6.6 dB en 100 ms para una reverb al 100 %; en el archivo completo, ±0.4 dB con mezcla al 20 %). El nivel no cambia (±0.3 dB).
  - BY VOICE es idéntico al bit a 1.6.0: 81 renders (9 casos × 44.1 / 48 / 96 kHz × ECO / GREAT / DIVINE). En CENTRED, UNISON, DUO y mono también.
  - A/B para escuchar: `build/spread_ab/A CENTRED` y `build/spread_ab/B BY VOICE`.
- **Fallo encontrado al medir (también en 1.6.0):** el render dependía del tamaño de bloque del DAW. Una voz cuya release terminaba dentro de un segmento seguía calculándose hasta el final del segmento, no del bloque de control. Su ruido interno avanzaba un número de muestras distinto según cómo cortara el host, y la siguiente nota en esa voz salía distinta muestra a muestra (estadísticamente igual): −3.6 dB de diferencia entre bloques de 1 y de 512 muestras en una frase de prueba. Los tests de determinismo no lo veían porque ninguna voz se reutilizaba después de terminar.
  - Arreglo: una voz que suena en algún momento de un bloque de control se calcula hasta el final de ese bloque (en silencio, con ganancia 0). Ahora los bloques de 1, 37 y 512 dan lo mismo, y es igual al bit al render de 1.6.0 con bloques de 512.
- **Interfaz:** las capturas MAIN de `docs/skins/` (LIGHT, NEON, IMPERIAL) solo cambian en el rectángulo del interruptor nuevo (1404–1480 × 670–716); el resto es idéntico píxel a píxel.
- **Comprobaciones:** 98 tests (5 nuevos en `test_spread.cpp`; el de la fase del grave cubre los dos modos), BY VOICE idéntico al bit a 1.6.0, `--check-migration` (sesión 1.6 → BY VOICE; sesiones 1.7 conservan su modo; instancia nueva, preset de fábrica y preset sin el parámetro → CENTRED), `--check-augury`, `--check-augury-gui`, `--check-skins`, `--check-preset-clicks` (0), auditoría de fábrica (0 fuera de rango), headroom de acordes (ningún acorde sobre −1 dBFS: SUN ATLAS −1.0, Anthology −1.4, AUSPICE −2.1, AUGURY Scenes −3.1) y pluginval estricto.
- La versión la decide el usuario: los instaladores 1.6.0 no incluyen esto.

## D-061 · Auditoría de todo el instrumento: rack y motor (2026-11-13)
Pedido del usuario: "revisa todo el instrumento, si hace falta corregir algo hazlo; revisa que el rack de todos los efectos funcione correctamente".
- **Método:** tres auditorías que pasan por el mismo código que el plugin (`FxRack`, `SynthEngine`), a 44.1 / 48 / 96 / 192 kHz.
  - Rack, 38 configuraciones (cada unidad y cada modo): nivel, balance L/R (total y solo wet), pico, cola a 5 y 20 s, DC, clic al encender y apagar. Señal: ráfagas de ruido rosa centrado. Una primera pasada con tonos fijos dio inclinaciones falsas en DELAY y REVERB (los tonos resuenan distinto en cada línea de retardo); el ruido no engaña.
  - Rack, 75 saltos con un tono sostenido: cada selector y cada control continuo de extremo a extremo. Medida: mayor segunda diferencia tras el salto sobre la mayor en régimen (≈1 = nada; > 4 = clic).
  - Motor: nivel y afinación por sample rate y calidad, robo de voces, retrigger y 22 saltos con un acorde sostenido.
- **Lo que estaba bien:** todo finito; sin DC; encender y apagar cualquier unidad, ≤ 1.3×; DELAY, PLATE y SPRING centrados; A4 a 0.03 dB y 0.06 cents entre los cinco sample rates y las tres calidades; robo de voces y retrigger ≤ 1.5×; los controles continuos del rack, ≈1×.
- **Fallos corregidos:**

| Fallo | Antes | Ahora |
|---|---|---|
| TAPE ECHO: el eco se iba a un lado según las cabezas (H1 sola, H3 sola; pares H1+H2, H2+H3) | ±2.7 dB; ±1.2 dB | 0.00–0.03 dB |
| REVERB ROOM / HALL / SHIMMER inclinadas a la izquierda | +0.4 dB | +0.2 dB |
| DRIVE FOLD sin compensación de nivel | +14.6 dB | +1.2 dB |
| Clic al cambiar un selector del rack con una nota sonando (modelo de DRIVE, modo de CHORUS, etapas del PHASER, TZ del FLANGER, PING-PONG, cabezas del eco, tipo de REVERB) | 6–104× | 0.7–1.6× |
| Clic al saltar el DECAY del HALL | 4.4× | 0.5× |
| Clic al cambiar el MODEL del filtro / la pendiente 24–12 dB | 326× / 61× | 2.4× / 0.8× |
| Escalones al mover HPF / PAN / SPREAD | 29× / 10× / 9× | 1.0× / 0.8× / 1.0× |
| Tras cargar un sonido, los efectos entraban con un fundido de 10 ms: el ataque de la primera nota sonaba sin ellos | 10 ms | desde la primera muestra |

- **Cómo:**
  - **Eco:** las cabezas se panean alrededor del centro de las que suenan (una sola, al medio; un par, a ±WIDTH/2); conservan la distancia entre ellas y el centro se desliza al mover el selector.
  - **Reverb:** las primeras reflexiones izquierdas llevaban 1.5 dB más de energía que las derechas; se reparten por igual con la misma energía total. DECAY del FDN, suavizado 50 ms.
  - **FOLD:** `sin(π/2·g·x)` pasa una señal baja a π/2 × DRIVE y se asienta en 0.707 rms al plegar. Compensación con la inversa de esa curva para una señal de línea nominal (0.1 rms), como los demás modelos. Ningún preset de los packs usa FOLD.
  - **Selectores del rack:** `FxRack` mantiene el modo con el que corre cada unidad. Si el selector cambia, la unidad se funde a cero en 10 ms con su modo, cambia en silencio y vuelve a entrar. Las que conservan memoria (cinta del eco, delay) la conservan; la reverb arranca con el tanque nuevo vacío, no con la cola vieja que guardaba.
  - **Arranque sin escalón:** una unidad que empieza vacía (al encenderla o al cambiar de circuito) corre 10 ms sin oírse mientras su entrada sube desde cero. Antes, la señal cortada a mitad de ciclo entraba como un escalón que cada toma, cabeza o repetición devolvía después. El FLANGER escribe siempre su línea seca (THROUGH-ZERO la encontraba vacía).
  - **Rack recién reiniciado** (sonido o sesión nuevos): las unidades encendidas están encendidas desde la primera muestra; el fundido de entrada lo pone el motor. El fundido de 10 ms queda para encender una unidad a mano.
  - **Filtro:** al cambiar MODEL, pendiente o modo con voces sonando, el bus de voces baja a cero en 3 ms, el circuito cambia ahí y vuelve en 5 ms. Sin voces, el cambio es inmediato.
  - **HPF, PAN, SPREAD:** se deslizan por bloque de control (30 ms). En reposo valen el parámetro exacto: BY VOICE sigue idéntico al bit a 1.6.0 (81 renders).
- **Lo que se deja como está, medido:**
  - TIME del DELAY y del eco y PREDELAY de la reverb, de un extremo al otro: 4.5–9.9×. Es el barrido de tono de una cinta que cambia de velocidad, por diseño (D-057).
  - DELAY PING-PONG: wet +1.1 dB a la izquierda; la señal entra por ese lado y la primera repetición es la más fuerte.
  - DRIVE TAPE: +0.5 dB a 96 y 192 kHz (el lazo de histéresis se integra a 4× el sample rate). BUS COMP en LIMIT con ataque de 0.1 ms: −0.6 / −1.3 dB a 96 / 192 kHz.
  - Las colas de reverb mueven el balance 2.6–6.6 dB en ventanas de 100 ms: es la cola difusa, independiente en cada canal.
- **Cambia el sonido de los presets** con eco en los modos de una cabeza o de par (se centra; el nivel no cambia) y, unas décimas, el reparto L/R de ROOM / HALL / SHIMMER.
- **Tests:** `tests/test_audit.cpp` (5 casos nuevos: 103 en total).
- **Comprobaciones:** 103 tests, `--check-migration`, `--check-skins`, `--check-augury`, `--check-augury-gui`, `--check-preset-clicks` (0), auditoría de fábrica (0 fuera de rango), headroom de acordes en los cuatro packs (ninguno sobre −1 dBFS: SUN ATLAS −1.0, Anthology −1.4, AUSPICE −1.4, AUGURY Scenes −3.1) y pluginval estricto. CPU sin cambio: ECO 5.2 %, GREAT 10.7 %, DIVINE 20.3 %.
- La versión la decide el usuario: los instaladores 1.6.0 no incluyen esto.

## D-062 · Versión 1.7.0 (2026-11-13)
El usuario pidió dejar el modelo mejorado: se publica como 1.7.0 con D-060 (SPREAD centrado, determinismo con el tamaño de bloque) y D-061 (auditoría del rack y del motor). Notas de la versión: `docs/release_notes_1.7.0.md`. 103 tests y pluginval estricto en verde con el binario 1.7.0. Los packs no cambian.

## D-063 · Ableton: la interfaz deja de cargar el hilo de mensajes (2026-12-09)
Pedido del usuario: "que no se trabe en Ableton". La interfaz de Ableton corre en el mismo hilo de mensajes que el editor del plugin: todo lo que el editor gasta ahí se lo quita a Ableton. El tamaño de la ventana no cambia.
- **Medición:** `augur_preset_audit --ui-load [segundos] [escala, 0 = como abre] [tocar 0/1/2] [pestaña]` abre el editor real en una ventana del escritorio, con el procesador a 48 kHz / 256 y, si se pide, un hilo de audio en tiempo real que sostiene un acorde de 5 notas (modo 2: además automatiza `flt_cutoff`, `flt_reso`, `osc1_pw` y `lfo_rate` en cada bloque, como la automatización de un DAW). Mide el CPU del hilo de mensajes, el del proceso sin el hilo de audio y el del audio (`ThreadCpu`: `GetThreadTimes` / `clock_gettime`). Siempre al tamaño con el que abre (75 % de ventana × 125 % de pantalla en este equipo): una ventana de prueba al 100 % no cabe en la pantalla, deja el horizonte fuera y da cifras engañosas.
- **Causas encontradas:**
  - Con Direct2D (el motor de JUCE 8 en Windows) cada ciclo de repintado tiene un costo fijo de 4–7 % del hilo a 30 Hz, aunque solo se rellene un color. El horizonte tenía su propio temporizador además del del editor: dos ciclos por cuadro.
  - Cada repintado del horizonte volvía a pintar debajo todo el escritorio: degradado, patrón, cabecera, tarjetas de la pestaña y marco de la tira.
  - Las 18 crestas del horizonte se reconstruían y se trazaban con `strokePath` en cada cuadro.
  - Cada cambio de un parámetro desde el host llegaba a su perilla por un mensaje asíncrono propio: con automatización, cientos de repintados por segundo.
- **Cambios:**
  - **Fondo en caché:** escritorio, cabecera, tarjetas de la pestaña visible y marco de la tira se dibujan una vez en una imagen a la escala física de la pantalla y se copian en cada repintado. Se invalida al cambiar de pestaña, de escala o el rango de teclas del ARP. Durante un cambio de tamaño se dibuja directo y la caché se rehace 300 ms después. El nombre del preset se dibuja encima, en vivo. FX y AUGURY separan su parte fija (`paintBackground`) de la que cambia.
  - **Horizonte:** sin temporizador propio; avanza con el del editor (`tick()`), un repintado por cuadro. Las crestas se reconstruyen solo cuando llega una nueva (cada dos cuadros) o cambia el tamaño. Cada relleno termina en la base de la cresta siguiente. Las líneas son cintas rellenas (dos cadenas cuadráticas desplazadas por la normal) en vez de `strokePath`. Lo que queda fuera del área a repintar no se dibuja. En los cuadros impares solo se repinta el cielo (el sol y las aves). Tras 2 s de silencio repinta a 15 Hz.
  - **Perillas, fader de nivel y cantidades de la matriz:** `PolledSliderAttachment` (copia de la lógica de `SliderParameterAttachment` de JUCE). Los cambios del host se recogen en el temporizador del editor a 30 Hz, junto con el horizonte; mover la perilla a mano escribe el parámetro al instante, como antes.
- **Resultados** (hilo de mensajes / proceso sin el audio, % de un núcleo, Direct2D, tamaño real):

| Caso | Antes | Ahora |
|---|---|---|
| En reposo | 10.5–11.3 % / 25–27 % | 3.9–4.3 % / ≈11 % |
| Tocando un acorde | 13.5–14.8 % / 28–35 % | 8.4–9.8 % / 24–30 % |
| Tocando + automatización de 4 parámetros | 33 % / 60 % | 15–16 % / 36–37 % |

  - Todas las pestañas tocando: 8–13 % del hilo. Sin el horizonte el editor gasta 0.5–1.6 %: lo que queda es el horizonte animado.
- **Descartado, medido:**
  - Renderizado por software: menos CPU total del proceso, pero más en el hilo de mensajes al tamaño real. Se queda Direct2D.
  - Dibujar el horizonte por software en una imagen: 38 % del hilo.
  - Uniones en inglete, trazos combinados, rectas en vez de cuadráticas: sin mejora.
- **Mismo aspecto:** capturas de todas las pestañas (`--snapshot`) contra las de antes: 0 píxeles distintos fuera del horizonte. En el horizonte, máximo 16/255 en 85 píxeles (cintas en vez de trazos). La captura vieja del navegador de presets tenía dos fallos de dibujo detrás del panel (una perilla sin aguja, un borde naranja en AMPLIFIER); la nueva no.
- **Audio, sin cambios:** `--cpu-presets [segundos]` toca cada preset de fábrica con un acorde de 5 notas y da el CPU y el bloque más lento. Motor: ECO 5.3 %, GREAT 10.7 %. Presets con efectos del rack: mediana 12–14 % de un núcleo, el más pesado 27–31 %. Algún bloque aislado pasa del 100 % de su duración, pero en tres pasadas nunca el mismo preset (Afterglow, Nightfall, Unison Monster y Warehouse en la primera; ninguno en la segunda; Fuzz Rave Stab en la tercera): son interrupciones del sistema sobre un hilo de prueba de prioridad normal, no un camino del código.
- **Comprobaciones:** 103 tests, `--check-skins`, `--check-augury`, `--check-augury-gui`, `--check-preset-clicks`, `--check-migration` y pluginval estricto.

## D-064 · AUGUR-5 SPATIAL: vista previa de la interfaz nueva (2026-12-10)
Pedido del usuario: una interfaz nueva, con todas las pestañas revisadas, alineadas y sin nada encimado, en tres temas (WHITE, DARK y NEON). Se entrega como un plugin aparte para probarla sin tocar el AUGUR-5 clásico.
- **Plugin aparte:** "AUGUR-5 SPATIAL", códigos `Tnlb` / `Au5s`, bundle `com.tonallab.augur5spatial`. Usa el mismo procesador, los mismos parámetros y los mismos presets que AUGUR-5. El clásico (`Au53`) conserva su editor. Lo único compartido que cambió fue en S1: el motor informa la nota de cada voz para los visores, con su test. El sonido no cambia.
- **Etapas:** S1 cabecera, tira inferior, horizonte con el FFT real de la salida y la página MAIN (1cbb1df). S2 MOD, ARP y VOICE (e8cd189). S3 FX, AUGURY y los paneles PRESETS y SETTINGS (d0399c5). S4 carga, validación y documentación.
- **Temas:** el tema y "reduce motion" se guardan en `TONAL LAB/AUGUR-5/spatial.xml`, en la carpeta de datos de la aplicación del usuario. Son preferencias del equipo, no del preset: todas las instancias abren con el último tema elegido.
- **Disposición:** `augur_spatial_check --check-layout` revisa texto sobre texto, texto sobre controles, texto recortado o apretado y márgenes contra el borde de cada sección. Cubre cada pestaña, los 9 editores de FX y los dos paneles, en los 3 temas: 48 combinaciones, 0 problemas.
- **Costo por cuadro** (ventana real, 125 % de pantalla × 120 % de ventana = 1.5x físico, Direct2D, bloque estable de 150 cuadros). Presupuesto: menos de 2 ms.

| Pestaña | Media | Peor |
|---|---|---|
| MAIN | 1.54 ms | 2.65 ms |
| MOD | 1.00 ms | 3.05 ms |
| ARP | 1.48 ms | 2.57 ms |
| VOICE | 1.42 ms | 2.11 ms |
| FX | 1.37 ms | 2.38 ms |
| AUGURY | 1.10 ms | 3.22 ms |

  - El primer bloque al abrir la ventana tarda de 190 a 480 ms en su peor cuadro: es el primer dibujo del fondo en caché, una sola vez.
- **Carga en el hilo de mensajes** (el de la interfaz del host, Ableton Live incluido). Medición nueva: `augur_spatial_check --ui-load <segundos> <escala, 0 = como abre> <pestaña> <instancias> [idle]` abre N instancias con su editor en ventanas reales. Un hilo de audio en tiempo real toca un acorde de 5 notas en cada instancia, una tras otra, como el hilo de audio de un host. Ventana al tamaño con el que abre (75 % × 125 %), pestaña MAIN, % de un núcleo:

| Caso | Hilo de mensajes | Proceso sin el audio |
|---|---|---|
| Clásico, 1 instancia, en reposo | 6.1 % | 10.0 % |
| SPATIAL, 1 instancia, en reposo | 3.9 % | 8.2 % |
| SPATIAL, 4 instancias, en reposo | 15.2 % | 38.7 % |
| SPATIAL, 8 instancias, en reposo | 24.4 % | 70.5 % |
| Clásico, 1 instancia, tocando | 15.8 % | 35.5 % |
| SPATIAL, 1 instancia, tocando | 14.0–16.8 % | 26.4–28.5 % |
| SPATIAL, 4 instancias, tocando | 42.5 % | 93.8 % |
| SPATIAL, 8 instancias, tocando | 67.5 % | 164 % |

  - El costo crece con cada editor **abierto**. Un editor cerrado no dibuja nada. Con 8 instancias tocando, el único hilo de audio de la prueba llega al 99 %: es el motor (unos 19–27 % por instancia con el preset de arranque), no la interfaz.
- **Cambio en S4:** tras 2 s de silencio, el horizonte dibuja 15 cuadros por segundo en vez de 30, la misma regla que D-063 aplicó al clásico. La tierra avanza a la misma velocidad, en pasos más grandes. El primer sonido devuelve los 30 cuadros en el cuadro siguiente. En reposo, con 1 instancia, el hilo de mensajes pasa de 9.0 % a 3.9 %, y el proceso de 18.9 % a 8.2 %.
- **Capturas:** `docs/spatial/`. Son 6 capturas al 100 %:
  - MAIN en WHITE y en NEON;
  - MOD en DARK con el arpegiador y la matriz activos;
  - FX en NEON con TAPE ECHO;
  - AUGURY en WHITE;
  - PRESETS en DARK.
- **Comprobaciones:**
  - 105 tests en verde.
  - pluginval estricto (nivel 10) en verde con AUGUR-5 SPATIAL.
  - `--check-layout`: 0 problemas.
- **Pendiente:** la prueba del usuario en Ableton Live. La fusión con `main` espera su aprobación.

## D-065 · AUGUR-5 con la interfaz nueva; el horizonte muestra las notas (2026-12-10)
Pedido del usuario: "termina todo el sinte como lo teníamos en su última versión pero con el nuevo GUI hasta terminar y que quede funcional todo". Durante el trabajo pidió algo más: el horizonte no se movía con los Hz de las notas.
- **Un solo plugin:**
  - AUGUR-5 (`Tnlb` / `Au53`, `com.tonallab.augur5`; los códigos no cambian) abre ahora la interfaz de D-064.
  - El plugin de vista previa AUGUR-5 SPATIAL (`Au5s`) se retira: nunca salió en una versión.
  - El editor anterior (`plugin/PluginEditor.*` y `plugin/gui/`) se borra y queda en el historial de git.
  - Procesador, parámetros, presets y sesiones no cambian: un proyecto o un preset de 1.7 abre igual.
- **Paridad con el editor anterior:** los dos usaban los mismos 190 parámetros fijos, más los dinámicos (`mm*`, `trim*`, `morph_*`). En funciones solo faltaba SHOW PARAMETER IDS, que se agrega en SETTINGS › DISPLAY, junto a REDUCE MOTION. Pone sobre cada control visible una etiqueta con su ID, para automatización y mapeo MIDI. Arranca apagado, como antes.
- **Temas:**
  - La interfaz nueva tiene WHITE, DARK y NEON; LIGHT e IMPERIAL no pasan.
  - Mientras el usuario no elija un tema, se hereda el skin de 1.7 (`settings.xml`): LIGHT abre WHITE, NEON abre NEON, IMPERIAL abre DARK.
  - La elección nueva se guarda en `spatial.xml`, en la misma carpeta.
- **Cada control probado como lo usa una persona** (`augur_spatial_check --check-controls`). La prueba recorre las 6 pestañas, los 9 editores de FX y SETTINGS, y usa cada control con el mouse:
  - perillas, barras y faders: arrastrar y doble clic;
  - grupos: elegir otra opción;
  - listas: elegir un ítem (`menuPickForTools`);
  - teclas y el contador de voces: un clic.

  Comprueba cuatro cosas:
  - que el parámetro se mueve en la dirección correcta;
  - que el host recibe un solo gesto completo (begin / end);
  - que el doble clic vuelve al valor por defecto;
  - que perillas y grupos siguen un cambio hecho desde el host.

  Resultado: 328 controles, 0 fallos. Cubre 221 de los 223 parámetros; MORPH X / Y los mueve el campo AUGURY, que se prueba aparte. Para encontrarlos, cada control lleva el ID de su parámetro como `componentID`, que también sirve para las etiquetas de SHOW PARAMETER IDS.
- **Comprobaciones de antes, pasadas a la interfaz nueva** (en `augur_preset_audit`, con los mismos nombres):
  - `--check-augury-gui`: teclas y mouse sobre el campo, vuelo A → D, UNDO / REDO, acorde sostenido en vuelo, RECALL, OMEN, CLEAR, escena de un preset.
  - `--check-skins` (alias `--check-themes`): dos ventanas abiertas y los temas pulsados en SETTINGS. Ambas ventanas se repintan, conservan su pestaña y el panel abierto, la elección se recuerda y, al volver a WHITE, cambian 0 píxeles fuera de lo animado.
  - `--snapshot`, `--paint-bench` y `--ui-load`, ahora sobre la interfaz nueva.
  - `--logo` dibuja con la interfaz nueva.
- **El horizonte y las notas:**
  - **Medición:** `augur_spatial_check --horizon-probe [carpeta]` toca notas sueltas y un acorde por el procesador real. Da las 64 bandas del horizonte y guarda una imagen de cada caso.
  - **Diagnóstico:** el análisis seguía bien las notas (55 Hz en la banda 6, 880 Hz en la 34). El dibujo no:
    - Lo recién oído nacía en el horizonte lejano, donde la perspectiva lo deja en 1 o 2 píxeles, y tardaba 1.8 s en llegar al frente.
    - El sonido agrandaba las olas casi por igual en todo el ancho, porque una sierra llena todas las bandas por encima de su nota. Las notas no se distinguían.
  - **Cambio:**
    - El espectro en vivo va al frente, sobre el eje de Hz, y cada momento se aleja hacia el horizonte. Lo que suena se ve al instante y a tamaño completo.
    - Contraste por banda `v² (1.6 − 0.6 v)`, para que la fundamental y los parciales fuertes sobresalgan del cuerpo del sonido.
    - Cresta propia del sonido de 0.22 a 0.42 (unidades del mundo) y oleaje de 1 + 2.2 s a 1 + 1.4 s.
  - **Resultado:** 220 Hz levanta su cresta junto a la marca "200" y su armónico cerca de "500"; 880 Hz junto a "1k".
- **Carga en el hilo de mensajes** (`augur_preset_audit --ui-load 8 0 <modo> 0`, ventana al tamaño con el que abre, % de un núcleo, hilo de mensajes / proceso sin el audio):

| Caso | Editor anterior | Interfaz nueva |
|---|---|---|
| En reposo | 6.1 % / 10.0 % (mismo día) | 6.2 % / 13.5 % |
| Tocando un acorde | 15.8 % / 35.5 % (mismo día) | 14.5 % / 27.9 % |
| Tocando + automatización de 4 parámetros | 15–16 % / 36–37 % (D-063) | 21.7 % / 43.2 % |

  - Con automatización cuesta más: cada perilla automatizada redibuja su anillo de LEDs con brillo en cada cuadro. Queda anotado como mejora posible.
- **Comprobaciones:**
  - 105 tests.
  - pluginval estricto (nivel 10) en verde con AUGUR-5.vst3, editor incluido.
  - `--check-layout`: 0 problemas en 48 combinaciones.
  - `--check-controls`: 0 fallos.
  - `--check-augury-gui`, `--check-skins`, `--check-augury`, `--check-migration` y `--check-preset-clicks` (0 clics).

## D-066 · AUGURY: vuelo continuo entre sonidos (2026-12-10)
Pedido del usuario: "en el augury había notado una distorsión medio fea de los sonidos cuando pasa de un preset a otro, ¿hay forma de darle continuidad?".
- **Medición:** `augur_preset_audit --augury-flights [carpeta]` recorre 8 vuelos entre sonidos de fábrica de familias distintas, como los vuela una persona:
  - acorde sostenido;
  - 1 s en A, 3 s de vuelo a B moviendo el ave cada 16 ms, 1 s en B.

  En cada vuelo reporta:
  - clics, con el detector de `--check-preset-clicks`;
  - los interruptores y elecciones que cambian en cada momento;
  - los 10 ms más fuertes y los 20 ms más débiles, contra las esquinas.

  Guarda un WAV de cada vuelo. El código de salida cuenta los clics y los vuelos más de 4 dB por encima de sus esquinas.
- **Causas encontradas:**
  - **Ajustes de un módulo apagado:** un efecto apagado en B aportaba igual sus ajustes guardados a la mezcla mientras seguía prendido por A. Melancholia Fuzz Pad → Vintage Keys: el FUZZ de A recibía SUSTAIN y VOLUME de las teclas, y el nivel saltaba de −26 a −14 dB a mitad del vuelo (+6.6 dB sobre las esquinas). Esa era la distorsión.
  - **Todos los interruptores a la vez:** formas de onda, semitonos, modelo de filtro, efectos on/off y tipo de reverb cambiaban juntos en x = 0.5. En un vuelo eso dio un clic (9.7x).
- **Cambio** (`AuguryModel::blendInto`, la misma mezcla para la GUI, el espejo y el hilo de audio):
  - **Módulos:** los 7 efectos del rack, FUZZ, el delay anterior y POLY-MOD, mientras están encendidos; cada oscilador mientras se oye o modula (anillo, FM, sincronía, fuente de POLY-MOD); el sub mientras se oye; cada ranura de la matriz con cantidad distinta de cero.
  - **De dónde salen los ajustes:** un módulo toma sus ajustes solo de las esquinas donde actúa.
  - **Cómo se desvanece:** su nivel (MIX, nivel del mixer, cantidad de la ranura) se suma solo desde esas esquinas. Así un efecto entra o sale desvaneciéndose con sus propios ajustes. Su interruptor queda encendido mientras alguna esquina con peso lo use.
  - **Dos esquinas que lo usan distinto:** si discrepan en un interruptor o una elección del módulo (onda, octava, semitono, tipo, modo, fuente o destino), el nivel pasa por cero justo donde cambia, en una curva suave sobre el 8 % del camino a cada lado.
  - **Osciladores escalonados:** el oscilador A cambia al 40 % del camino y el B al 60 %, para que siempre suene uno.
  - **Esquinas exactas:** en cada esquina el sonido es exactamente el suyo, como antes (`--check-augury`, `--check-augury-gui`).
- **Resultados** (8 vuelos):

| | Antes | Ahora |
|---|---|---|
| Clics en vuelo | 1 (9.7x, en el cambio) | 0 |
| Lo más fuerte del vuelo contra las esquinas | hasta +6.6 dB | hasta +3.3 dB |
| Salto de nivel en el cambio (Melancholia → Vintage Keys) | −26 → −14 dB en un instante | −23 → −19 → −17 dB, gradual |
| Lo más débil del vuelo contra las esquinas | −4.2 a +0.4 dB | −9.7 a +5.0 dB |

  - El peor bache, −9.7 dB durante unos 0.2 s, está en Sync Lead → Fat Bass: el oscilador A, que casi solo forma ese sonido, pasa por cero al 40 % para cambiar su sincronía y su afinación sin un salto.
  - Sin cambio: el modelo de filtro, las ondas de los LFO, ARP y LEGATO siguen cambiando en x = 0.5 sin desvanecerse. No tienen un nivel que bajar y no dieron clics.
- **Tiempo real:** la mezcla usa solo memoria fija (`maxModules` = 24); los módulos se arman una vez, en el constructor.

## D-067 · Las pantallas de los efectos, en 3D (2026-12-11)
Pedido del usuario: las pantallas de los efectos (Hz, etc.) más llamativas y futuristas, que se vean en 3D, como el horizonte pero de acuerdo con cada efecto, para que no sean tan planas ni simples.
- **Una cámara para todas** (`FxScreens.cpp`, `Camera`):
  - mira sobre el piso de la pantalla hacia un horizonte; x va a lo ancho, z hacia el fondo, y hacia arriba;
  - las líneas se afinan y se desvanecen con la distancia;
  - las filas se dibujan del fondo al frente, y el área bajo cada una, rellena con el vidrio de la pantalla, oculta lo que queda detrás;
  - el piso es una grilla luminosa con un resplandor del color del efecto en el horizonte, y queda en caché.
- **Una escena por efecto:**
  - **DRIVE:** la misma forma de onda por la curva del modelo, de un nivel suave al fondo a la saturación completa al frente.
  - **CHORUS:** cada línea BBD es una hélice que gira con su LFO; las muestras ("baldes") viajan hacia la salida, al frente.
  - **PHASER y FLANGER:** la respuesta en Hz de cada momento del barrido; el presente al frente y el pasado alejándose. Se ve el movimiento de los notches.
  - **DELAY:** las repeticiones son columnas de luz en un corredor diagonal, con alturas en dB para que se lea toda la serie. Un pulso recorre el corredor al ritmo del eco.
  - **TAPE ECHO:** el loop de cinta en perspectiva, con el óxido girando, los cabezales encendidos según el MODE y el resorte como una bobina que vibra al sonar.
  - **REVERB:** el relieve de la caída, con la frecuencia a lo ancho y el tiempo hacia el frente: el golpe al fondo y la cola acercándose. Los agudos caen antes con DAMPING y los graves bajan bajo LOW CUT. Una barrida de luz recorre el tiempo.
  - **BUS COMP:** la reducción de ganancia de los últimos momentos como columnas en diagonal, el presente al frente, con su escala en dB.
  - **FUZZ:** cuatro paneles de vidrio en profundidad (entrada, etapa 1, etapa 2, tono), cada uno con su nombre en la parte que queda a la vista.
- **Movimiento:**
  - cada escena se mueve mientras su efecto está encendido;
  - apagado o con REDUCE MOTION, queda quieta y se repinta solo cuando cambia un parámetro;
  - las escenas de PHASER, FLANGER y BUS COMP guardan los últimos 44 cuadros de su valor en vivo.
- **Costo** (ventana real, 1.5x físico, cada escena moviéndose; medición solo con `AUGUR_SPATIAL_FX=<n>`, que abre esa escena con su efecto encendido): de 0.96 a 1.95 ms por cuadro de media, dentro del presupuesto de 2 ms. PHASER y FLANGER pasaron de 22 a 18 filas tras medir 2.07 ms. `augur_spatial_check --bench-fx` mide cada escena fuera de ventana; su imagen nativa nueva por cuadro exagera el costo (5–10 ms), así que manda la ventana real.
- **Comprobaciones:**
  - `--check-layout`: 0 problemas, con los 9 editores en los 3 temas.
  - Capturas: `docs/spatial/fx_scenes_neon.png` (las 9 escenas, encendidas) y `docs/spatial/neon_fx_echo.png`.
  - `--snapshot ... fx<n> fxon` toma la captura con el efecto encendido.

## D-068 · AUGURY: el campo MORPH en 3D (2026-12-11)
Pedido del usuario: "la pantalla del augury, ¿se podría mejorar?", en la línea de D-067.
- **El campo es un terreno en perspectiva suave:**
  - A y B quedan al fondo, C y D al frente; el borde lejano mide 1 / 1.35 del cercano;
  - la grilla luminosa se desvanece hacia el fondo, sobre ella se apoyan los dos círculos del templum, y un cielo nocturno con estrellas brilla más allá del terreno;
  - todo eso es fijo y queda en caché.
- **La mezcla, a la vista:**
  - cada esquina con sonido levanta un faro de su color, tan alto como su peso en la mezcla, con un charco de luz al pie;
  - del ave salen hilos de luz a cada esquina, más gruesos y brillantes cuanto más pesa;
  - el ave proyecta sombra y emite un anillo al posarse;
  - los nombres van al costado de las esquinas lejanas, fuera del terreno, y debajo de las cercanas.
- **Mano exacta:** el ave va al punto del terreno bajo el cursor (la inversa de la proyección).
  - `MorphField::pointFor` dice dónde se ve cada punto, y `--check-augury-gui` apunta con él.
  - Pasa entero: las esquinas son exactamente su sonido y el centro es el promedio del corte.
- **Costo** (ventana real, 1.5x físico, el ave volando en círculo; medición solo con `AUGUR_SPATIAL_FLY=1`):
  - con los faros y los hilos pintados con degradados, 2.6 ms por cuadro;
  - el campo plano anterior, en el mismo vuelo, costaba 1.30 ms;
  - la causa: crear el pincel de cada degradado en cada cuadro. Con colores sólidos quedó en 1.31 ms, igual que antes.
- **Comprobaciones:**
  - `--check-augury-gui` y `--check-layout`: 0 problemas.
  - `--snapshot out.png <tema> 1 5 demo`: AUGURY con cuatro sonidos y el ave entre ellos.
  - La captura está en `docs/spatial/white_augury.png`.

## D-069 · Versión 1.8.0 (2026-12-11)
El usuario aprobó el siguiente paso ("perfecto, ahora sigue con lo siguiente"): fusionar la rama `gui-spatial` en `main` y publicar 1.8.0.
- **Contenido:** D-064 a D-068 (la interfaz nueva, el horizonte con las notas, el vuelo continuo de AUGURY y las pantallas en 3D de los efectos y de AUGURY).
- **Notas de la versión:** `docs/release_notes_1.8.0.md`.
- **Guía rápida del instalador** (`installer/win/guide.html`) al día: temas en lugar de skins, REDUCE MOTION, SHOW PARAMETER IDS en SETTINGS, tamaños de 75 a 200 %, las pantallas 3D, el campo de AUGURY y el horizonte.
- **Compatibilidad:** parámetros, presets y packs sin cambios. El sonido solo cambia a mitad de un vuelo de AUGURY entre sonidos distintos (D-066).

## D-070 · Auditoría del instrumento: perillas, osciladores y fase (2026-12-11)
Pedido del usuario: "revisa que todo funcione bien en AUGUR, si los osciladores funcionan bien, cada perilla, que no haya fase, etc.".
- **Medición:** `augur_preset_audit --audit-instrument [reporte]` usa el plugin real a 48 kHz y bloques de 256. Cada toma empieza igual: voces nuevas, la rueda de pitch al centro, sin presión, la rueda de modulación y el pedal en reposo.
- **1. Cada perilla:**
  - **Método:** se mueven los 221 parámetros (MORPH X / Y los prueban las comprobaciones de AUGURY) desde el sonido Init, cada uno con lo que necesita para actuar. Por ejemplo:
    - su efecto encendido;
    - la onda de pulso para PULSE WIDTH, PW A y PW B de POLY-MOD y WHEEL-MOD;
    - el tipo SHIMMER para SHIMMER y PITCH;
    - SUSTAIN para el RELEASE de la envolvente de modulación;
    - una velocidad de LFO o un tiempo de delay distintos de la división del tempo, para los SYNC;
    - una segunda nota para GLIDE, LEGATO y RETRIG;
    - la rueda de pitch para BEND UP / DOWN;
    - presión para AFTERTOUCH;
    - ocho voces para los trims;
    - el render offline para OFFLINE QUALITY.
  - **Qué se mide:** cada valor tiene que cambiar el espectro, el nivel, el nivel en el tiempo, el ancho estéreo o el balance. Dos tomas iguales difieren en 0.0000 dB.
  - **Resultado:** 0 parámetros muertos y nada no finito.
    - Cambian poco (menos de 0.5 dB, como se espera): los trims de una sola voz entre ocho y OFFLINE QUALITY (solo el sobremuestreo).
    - Pasan de 0 dBFS con un acorde: LEVEL, DRIVE OUTPUT y COMP MAKE-UP al máximo, ganancias que pone quien toca.
- **2. Osciladores:**
  - **Afinación** con VOICE DETUNE en 0: OSC A y OSC B a ±1.1 cents de C2 a C7, y +2.6 cents en C1 (la resolución del DAC del Prophet es de 0.78 cents).
  - **VOICE DETUNE** en 0.3, su valor de fábrica, separa a propósito los osciladores de cada voz: +3.3 / −1.0 cents en la primera voz. Es el batido del Prophet, no un error.
  - **Armónicos contra las formas ideales:**
    - sierra: H2 a H5 entre 0.4 y 0.6 dB por debajo de 1/n;
    - pulso 50 %: impares exactos, pares a −39 dB;
    - pulso 25 %: H2 −2.9 dB (ideal −3.0), H4 a −38 dB;
    - triángulo: H3 −21.5 dB (ideal −19.1), pares a −64 dB o menos.
  - **Intervalos** a ±0.5 cents: octava ±1, +7 y −12 semitonos, FINE ±50 y MASTER TUNE +100.
  - **SYNC** devuelve el período de OSC B: +60 dB en la frecuencia de la nota.
  - **LO FREQ** saca a OSC B del audio: −65 dB en la nota.
  - **KBD apagado:** OSC B queda fijo en 260.7 Hz.
  - **A + B a la misma altura:** +4.4 dB sobre A sola; nunca se cancelan.
  - **El ruido** cubre de 50 Hz a 13 kHz.
  - **El filtro autooscilando** sigue el teclado a 1195 cents por octava.
- **3. Fase**, en los 170 sonidos de fábrica con un acorde:
  - L/R en oposición: ninguno.
  - Peor pérdida al sumar a mono: 2.4 dB (Phaser Wind).
  - Peor pérdida del grave (debajo de 150 Hz) en mono: 2.39 dB, dentro de los 3 dB de la ley de paneo, el criterio de D-057.
  - La correlación del grave baja hasta 0.36 en algunos pads porque sus voces están paneadas en fase (cada voz POLY es una fuente mono). Eso no cancela nada en mono.
- **Correcciones de la medición, no del instrumento:**
  - Una primera corrida dio −197 cents de afinación: el BEND DOWN de una toma anterior seguía aplicado. Ahora cada toma recentra los controles.
  - Siete perillas "muertas" eran contextos que faltaban (ver arriba).
  - "A + B" pedía +1.5 dB cuando dos sierras en fase opuesta suman 0 dB.
  - "Grave fuera de fase" usaba la correlación en lugar de la pérdida en mono.
- **Sin cambios en el instrumento:** no apareció ningún defecto.
- **Versión en las propiedades del archivo** (añadido el 2026-12-15): los binarios del primer instalador 1.8.0 decían 1.7.0 en las propiedades de Windows, aunque el plugin informaba 1.8.0 a los DAW (`JucePlugin_VersionString`). Causa: JUCE genera `Augur5_resources.rc` solo cuando falta, y ese archivo depende del ícono, no de la versión. Ahora `plugin/CMakeLists.txt` lo borra al configurar si su versión no es la del proyecto. Se recompiló, pluginval pasó de nuevo y se reemplazó el instalador del Escritorio y de `Desktop\tonal`.

## D-071 · Sesiones y racks de Ableton, instalador solo con el plugin (2026-12-15)
Pedidos del usuario:
- "en Ableton, cuando guardas desde Instrument Rack un sonido, parece que no guarda el preset del AUGUR; revisa solo eso";
- el instalador "profesional": solo el plugin, y los packs aparte "por si ya entran a la venta";
- una carpeta de AUGUR-5 en el Escritorio con los packs;
- la instrucción del rediseño para MANTIS-37 y PYTHIA 32.

**Medición: `augur_host_check <AUGUR-5.vst3> [estado.bin]`** (adaptado del de MANTIS-37). Carga el VST3 real con el hosting VST3 de JUCE, como un DAW, y prueba tres caminos:
- guardar la sesión;
- cerrar y reabrir: una instancia nueva recibe el estado antes de `prepareToPlay`, como un set reabierto o un rack soltado en una pista;
- restaurar sobre una instancia que ya suena.

En cada camino compara los 223 parámetros, el nombre del preset, el orden de los efectos, la escena de AUGURY y el sonido. `estado.bin` es el `<ProcessorState>` que Live guarda en un `.als` o `.adg` (gzip). Se probó con el único proyecto de Live del usuario que usa AUGUR (`Desktop/mantis Project/TONAL.als`, "Distant Section", guardado con 1.5.0), en solo lectura. No había racks `.adg` con AUGUR.

**Lo que se encontró:**
1. **Nombre, parámetros, orden de efectos y escena: siempre volvieron bien.** El estado guardado estaba completo.
2. **AUGUR nunca avisaba al host del estado que no son perillas** (el preset elegido, el orden de los efectos, la escena de AUGURY). JUCE traduce ese aviso a `setDirty` de VST3, y Live lo usa para saber que el estado de un plugin cambió. Ahora el temporizador de 10 Hz del procesador compara esos tres datos y avisa cuando cambian (`noticeStateOutsideParameters`). Restaurar una sesión o un rack no cuenta como cambio: abrir un proyecto no lo marca como modificado. Live no se puede correr desde aquí; es el mecanismo que JUCE prevé para eso.
3. **Un sonido restaurado justo después de soltar una nota arrancaba desde la cola anterior.**
   - Con "Distant Section" (ataque de 1 s, release de 4 s), la instancia que ya sonaba quedaba 5 dB por encima de la reabierta (rms 0.98 contra 0.56).
   - Es lo que se oye al soltar un rack o elegir un preset en una pista que acaba de sonar: la primera nota no suena como el sonido guardado.
   - Ahora `SynthEngine::clearTails`, que corre en silencio durante el cambio de sonido, devuelve a reposo las voces cuya tecla está suelta. Las notas pulsadas (tecla o pedal) siguen sonando.
   - Test: "A sound changed right after a released note starts from silence; a held note keeps sounding".
4. **La rotación de voces seguía desde donde quedó.**
   - Cada voz tiene su variación analógica (ANALOG AGE), así que el mismo acorde caía en otras voces y medía 1.4 dB distinto.
   - Con ANALOG AGE en 0 la diferencia era de 0.41 dB, lo que confirmó la causa.
   - Ahora, si no suena nada tras el cambio, la rotación vuelve a la primera voz.
- **Resultado:** el estado real de Live restaurado sobre una instancia que sonaba queda a −0.25 dB de la reabierta (PASS, criterio 0.5 dB). La sesión hecha en el plugin (valores al azar, un nombre y otro orden de efectos) vuelve con todo igual.
- **Instalador profesional** (Windows y macOS):
  - instala solo el plug-in: VST3 y aplicación en Windows; VST3, AU y aplicación en macOS;
  - SUN ATLAS sale de los instaladores: los packs son productos aparte y se instalan desde el plug-in (SETTINGS › INSTALL PACK);
  - el instalador de Windows ya no borra ni toca la carpeta de una librería instalada antes;
  - `readme.txt`, la guía rápida, la bienvenida de macOS, su README y las notas de 1.8.0 lo dicen.
- **Escritorio:** `Desktop/AUGUR-5` con el instalador, las notas y `Packs de presets` (SUN ATLAS, Anthology Vol.1, AUSPICE y AUGURY Scenes, los zips de `packs/dist`, iguales a los de `Desktop/tonal`).
- **MANTIS-37 y PYTHIA 32:** la tarea del rediseño quedó en `TAREA_REDISENO_DESDE_AUGUR/TAREA.md` de cada proyecto. Contiene las condiciones del usuario, qué leer de AUGUR, qué hacer y las reglas medidas aquí. No se tocó nada más de esos proyectos.
- **MANTIS-37 y PYTHIA 32, segunda tarea** (a pedido: "exactamente con lo mismo que terminaste, asígnale las tareas"). Quedó en `TAREA_SESIONES_INSTALADOR_DESDE_AUGUR/TAREA.md` de cada proyecto y cubre:
  - las sesiones y racks de Ableton: el aviso del estado fuera de los parámetros, el sonido cargado desde el silencio, la rotación de voces y `host_check` con los `.als` del usuario;
  - el instalador solo con el plugin en Windows, macOS, Linux y la versión portable;
  - la carpeta del producto en el Escritorio con sus packs;
  - la revisión de perillas, osciladores y fase de D-070, con sus errores de medición.

  La tarea dice lo que cada proyecto ya tiene: `host_check`, `--wiring`, la instalación de packs y, en MANTIS, el arreglo de la cola.

## D-072 · El instrumento modelado en 3D, como el de PYTHIA 32 (2026-12-23)

Tarea de la sesión de PYTHIA 32 (`TAREA_GABINETE_3D_DESDE_PYTHIA/TAREA.md`). El usuario pidió "que el GUI sea muy parecido al de PYTHIA en 3D". Solo cambia la interfaz: el sonido, los parámetros, los presets y el estado no se tocan.

**La herramienta.** `tools/knob_lab` (`augur_knob_lab`) es el trazador de rayos de PYTHIA, copiado y adaptado a AUGUR. No se compila contra la carpeta de PYTHIA. Trabaja así:
- traza campos de distancia (SDF), con 4×4 muestras por píxel;
- ilumina con un estudio de luces: caja suave, tira de luz y contraluz;
- sombrea los recubrimientos con GGX y el metal torneado o cepillado con Ward anisotrópico;
- agrega oclusión ambiental y la sombra suave de cada pieza.

Las constantes que comparte con la interfaz están en `plugin/spatial/KnobArt.h`: la cámara a 24°, la geometría de cada estilo y las piezas.

Comandos nuevos:
- `sheet`: la hoja de perillas por acabado. Cada estilo sale con la línea en el color de su sección y con la línea neutra.
- `cases`: los laterales candidatos de cada tema, puestos sobre una captura real de ese tema.

**Acabados que eligió el usuario** con la hoja y los tableros:

| Tema | Perillas | Gabinete (laterales) |
|---|---|---|
| WHITE | cuerpo blanco satinado, tapa de aluminio torneado | laca blanca, canto interior de aluminio |
| DARK | cuerpo grafito, tapa de aluminio torneado | aluminio grafito cepillado a lo largo, canto pulido |
| NEON | aluminio anodizado violeta, tapa de acero violeta | aluminio anodizado violeta, canto pulido |

- **La línea** va en el color de la sección: naranja en OSC A, azul en OSC B, verde en LFO. Es pintura, no luz.
- **Sin madera.** El instrumento de referencia tiene laterales de madera, y la nota legal no deja copiar sus materiales.
- **Opciones descartadas:**
  - en WHITE: la perilla toda de metal, el aluminio satinado y el mineral blanco;
  - en DARK: el negro con canto naranja;
  - en NEON: el vidrio negro con canto magenta. Este canto y el naranja se leían como una línea encendida.

**Medido al portar:**
- El estudio de luces de PYTHIA está hecho para paneles oscuros. Bajo esa luz, una capa blanca llega a lo sumo a `cb` y se ve gris.
- Por eso el ajuste por bisección (`fitted`) ahora deja que una capa refleje hasta 2.5 veces su luz. Es la exposición del estudio para un instrumento blanco y se aplica solo a esas capas.
- Así la tecla y la placa de WHITE dan `ffffff` exacto, y el cuerpo blanco de la perilla da `f1f3f6`, el blanco del escritorio.

### Etapa 1: perillas

- **`LedKnob` ya no tiene anillo de LEDs.** La clase conserva el nombre, como en PYTHIA.
- **Estilo por tamaño** (`styleFor`):
  - TURRET en las chicas (34 y 36 px);
  - KNURL en las medianas (40 a 48);
  - SKIRT en las grandes (58 y 64).
- **Nada se achica.**
  - El cuerpo mide lo que medía el domo.
  - Donde estaba el anillo va una escala impresa de 11 marcas, de 1.13 a 1.27 radios. Ocupa el mismo lugar que el anillo.
  - En una perilla bipolar, la marca del centro es la más larga.
- **La línea** se pinta en tiempo real con la misma cámara, en el color de la sección y con 1.5 px de ancho mínimo.
- **El cuerpo** viene de las imágenes del trazador:
  - KNURL: 6 cuadros por diente, de 40 dientes;
  - SKIRT: 8 cuadros por diente, de 32 dientes;
  - TURRET: 1 cuadro, porque es liso.
  - `KnobBodies` las reduce por área a cada tamaño y densidad, y las guarda en caché.
- **La perilla en reposo** queda en una imagen. Se vuelve a dibujar cuando su valor se mueve (`PixelCache::invalidate`).
- **Imágenes:** 9 PNG en `plugin/resources/knobs` (3 estilos × 3 temas), 535 KB en total. El render tarda 25 s.

**Comprobaciones:**
- `--check-layout`: 0 problemas.
- `--check-controls`: 328 controles, 221 de 223 parámetros, 0 fallas.
- 106 tests y pluginval estricto en verde.
- `git diff --stat`: solo la interfaz, sus imágenes, la herramienta y su target.

**Tiempo por cuadro** en la ventana real (`--ui-load 12 1.2 <pestaña> 1` con `AUGUR_SPATIAL_FRAMES`). Es 1.5x físico, con el acorde sonando; se toman los últimos 150 cuadros, en dos corridas, en ms de media:

| Pestaña | Antes (domo y anillo) | Después (perilla modelada) |
|---|---|---|
| MAIN | 1.54 – 2.99 | 1.45 – 1.47 |
| MOD | 0.87 – 1.29 | 0.87 – 1.01 |
| FX | 1.51 – 1.53 | 1.56 – 1.66 |

El costo no cambió. El "whole canvas" de `--bench` no sirve para comparar: pinta en una imagen de software las imágenes nativas en caché, y eso solo pasa en esa prueba.

### Etapa 2: teclas, placas y faders

Las piezas salen de `augur_knob_lab parts`: 12 PNG (tecla arriba y abajo, placa, tornillo y tapa de fader por tema), 113 KB en total, render de 6 s. `ModelArt` (`Look.cpp`) las decodifica una vez por tema, las reduce por área a cada densidad y guarda cada tamaño en caché. El lienzo retiene un `SharedResourcePointer<ModelArt>`: si no, la caché se borraría al terminar cada dibujo.

**Teclas.**
- Son teclas cuadradas modeladas (esquina de 3 px) en su recorte del panel. Suben 8 px y bajan a 4 px cuando se pulsan o se encienden.
- La tecla y su recorte se estiran en 9 partes: la fila y la columna uniformes del medio se repiten, y las esquinas quedan intactas.
- **Se conserva lo de AUGUR:** encendida, la cara se ilumina por dentro en el color de la sección, y la luz no sale de la cara. PYTHIA pone un LED en la tapa; aquí el interruptor sigue siendo obvio.
- Usan la misma tecla `Key`, `KeyGroup` (cada opción es una tecla y la luz pasa de una a otra), las pestañas y las unidades de FX.
- La cara modelada mide 2 px menos que la tecla. Por eso:
  - el margen del texto baja de 10 a 8 px ("BY VOICE" se comprimía al 95 %);
  - con la luz arriba, el texto baja 4 px para no pisarla.
- Una tecla en reposo queda en una imagen, como en PYTHIA.

**Placas.**
- Cada sección es una placa modelada con cara frontal (`plateThick` 14 px, se ven 5.7 px).
- El canto superior va en metal y lleva un tornillo de cabeza hexagonal en cada esquina, cada uno girado a su manera.
- La luz baja sobre la cara, del color de la placa a `slabBottom`.
- NEON conserva su tubo de luz alrededor de cada sección.

**Faders.**
- El LEVEL pierde la escalera de LEDs.
- Ahora tiene una escala impresa de 11 marcas, la ranura cortada en el panel, una línea de nivel en el color de la sección (pintura) y la tapa modelada con su línea pintada.

**Comprobaciones:**
- `--check-layout`: 0 problemas en los tres temas, todas las pestañas, editores de FX y paneles.
- `--check-controls`: 328 controles, 0 fallas.
- 106 tests y pluginval estricto en verde.

**Tiempo por cuadro** a 1.5x físico, en la ventana real:

| Pestaña | Antes de D-072 | Etapa 2 |
|---|---|---|
| MAIN | 1.54 – 2.99 ms | 1.63 – 1.86 ms |
| MOD | 0.87 – 1.29 ms | 0.85 – 1.17 ms |
| ARP | — | 1.36 – 1.48 ms |

Todo queda bajo 2 ms. MAIN subió unos 0.2 ms contra la etapa 1. Las teclas no eran la causa: con la caché de teclas, la cifra no cambió.

### Etapa 3: el valor escrito

**Clic derecho** sobre una perilla, un fader o una barra de cantidad de la matriz abre un campo con el valor exacto.
- El campo muestra el texto del propio parámetro, seleccionado ("1.20 kHz", "-3.0 dB").
- Return fija lo escrito como un solo gesto para el host.
- Escape o un clic fuera lo deja como estaba.
- El doble clic sigue volviendo al valor por defecto.

**Cómo se lee lo escrito.** Los parámetros del núcleo de AUGUR no traen `valueFromText`: JUCE leería "75 %" como 75 y lo llevaría al tope. El parámetro no se toca (los IDs y el estado quedan iguales); el campo lee la escala del texto del parámetro:
- Con el texto en el tope del rango sabe cuántas unidades mostradas vale una unidad del valor: 100 para un 0..1 en %, 1000 para segundos mostrados en ms, 1 para Hz, dB, st o ct.
- "k" o "kHz" multiplica por 1000; "s" vale 1000 ms, "ms" vale 1.
- Un número sin unidad está en la unidad que muestra el fondo del rango: "800" es 800 Hz, "20" sobre un ataque es 20 ms, "4" sobre el decay del reverb es 4 s, "45" es 45 %.
- Una elección o un switch toma su nombre ("lp", "on") o el número que muestra ("12" para "12 dB", "1" para "+1").
- "-inf" lleva un nivel al fondo; un texto sin número ni nombre no cambia nada.

**El campo del fader** es más ancho que el fader (68 px; "-12.0 dB" son 8 caracteres). Va en la sección, sobre el nombre del fader, a 3 px de los nombres de las perillas de al lado.

**Comprobaciones:**
- `--check-controls`: 328 controles, 0 fallas.
  - En cada perilla, fader y barra: el texto del parámetro en otro valor, Return (muestra ese texto, un gesto, el campo se cierra) y Escape (nada cambia).
  - 17 entradas a mano: "1.2k", "800", "3.5 kHz", "20", "0.5 s", "1.5s", "45", "45%", "-30", "-12", "-inf", "4", "250", "7 st", "1", "12" y "on".
  - "abc" y un campo vacío no se toman.
  - En total, 158 valores escritos.
- `--check-layout`: 0 problemas.
- 106 tests y pluginval estricto en verde.
- `--snapshot ... typing=<id>` deja el campo abierto en la captura. Revisado en los tres temas: perilla, fader y barra.

**Tiempo por cuadro.** MAIN mide 1.73 – 1.98 ms. HEAD, sin esta etapa y medido en la misma sesión, mide 1.86 – 1.98 ms. La etapa no pinta nada nuevo: la diferencia con la etapa 2 es la carga de la máquina. El margen bajo 2 ms es corto antes de la caja.

### Etapa 4: el gabinete

El instrumento queda dentro de su gabinete, como en PYTHIA 32 (`466af45` allí), y el panel queda nítido. JUCE solo transforma en afín: un trapecio del panel remuestrearía el texto y los clics no caerían donde se ven. Por eso se modela el gabinete alrededor y el panel no se deforma.

**Tres niveles** (constantes en `KnobArt.h`):
- El riel trasero, con el encabezado encima, 16 px más alto. Su canto en la fila 100 lleva la luz naranja al centro que tenía la regla del encabezado, que se va.
- El panel. Las sombras de las secciones terminan en su borde frontal, en la fila 756 (recorte).
- La cubierta de la franja, 30 px más baja.
- Cada borde lleva su canto con luz (el metal de las placas; en NEON, un tubo naranja o cobalto), su cara frontal oscura y su sombra hacia el músico.

**Laterales.** `augur_knob_lab case` los traza con la misma cámara y las mismas luces que las perillas (27 s los tres temas; 137 a 153 KB cada PNG). Van en los márgenes de 52 px que ya existían: nada se achica.
- Son más altos que todo: 40 px sobre el panel.
- La vista es oblicua: un punto a una altura h se corre lean·h hacia el borde. lean va de 0.10 arriba a 0.34 abajo.
- Los materiales aprobados:
  - WHITE: laca blanca con canto de aluminio;
  - DARK: aluminio grafito con canto;
  - NEON: anodizado violeta con canto cromado y un tubo naranja en el canto interior.
- Van en la imagen de fondo en caché, así que no cuestan por cuadro.

**Ajustes en AUGUR:**
- El pie "ANALOG SOUL / DIGITAL PRECISION" pasa de x 52 a 66, fuera de la sombra del lateral (como en PYTHIA).
- Para el chequeo de layout, cada lateral se registra como un cuerpo, del borde de la ventana al pie de su pared (44 px). Un texto o un control a menos de 4 px cuenta como problema.

**Comprobaciones:**
- `--check-layout`: 0 problemas en los tres temas, todas las pestañas, editores de FX y paneles, con los laterales registrados.
- `--check-controls`: 328 controles, 158 valores escritos, 0 fallas.
- 106 tests y pluginval estricto en verde.
- Capturas revisadas: MAIN en los tres temas (y las esquinas a 1.5x), MOD en NEON, FX en DARK, AUGURY y SETTINGS en WHITE.

**Tiempo por cuadro** a 1.5x físico, en la ventana real:

| Pestaña | Etapa 3 / HEAD, misma sesión | Etapa 4 |
|---|---|---|
| MAIN | 1.73 – 1.98 ms | 1.83 – 1.94 ms |
| MOD | 0.84 – 1.37 ms | 1.20 – 1.27 ms |
| ARP | 1.42 ms | 1.42 – 1.43 ms |

Todo queda bajo 2 ms y el gabinete no cambia el costo.
- Por control (`--profile`, render por software, 1.5x), lo que más cuesta en MAIN es el horizonte (6.1 ms, con su propio hilo) y las pantallas que se mueven: medidores de voces 2.3 ms, filtro 2.0 ms.
- La barra de pestañas cuesta 2.4 ms, pero solo repinta al deslizar.
- Si hace falta más margen, el lugar es ahí, no en el gabinete.

## D-073 · Versión 1.9.0 (2026-12-23)
El usuario dio por terminada la interfaz en 3D ("ya quedo listo") y pidió los instaladores de Windows y macOS en `Escritorio\AUGUR-5`. Como en PYTHIA, los instaladores llevan solo el plug-in y los packs van aparte.
- **Contenido:** D-071 (sesiones y racks de Ableton, instalador solo con el plug-in) y D-072 (el instrumento en 3D, el valor escrito con clic derecho y el gabinete).
- **Por qué 1.9.0 y no otra 1.8.0:** la 1.8.0 del escritorio no trae el 3D, y macOS se quedó en 1.7.0. Un número nuevo distingue los dos instaladores.
- **Notas de la versión:** `docs/release_notes_1.9.0.md`. Incluye una sección para quien viene de 1.7, porque 1.8.0 no salió para macOS.
- **Guía rápida del instalador** (`installer/win/guide.html`):
  - nuevo: el valor exacto con clic derecho y el gabinete de cada tema;
  - el color de acento baja de `#c8552f` a `#a8431f` para un contraste de 4.8:1 sobre el fondo (antes 3.5:1).
- **Compatibilidad:** parámetros, presets y packs sin cambios. El sonido es el de 1.8.0.
