# AUGUR-5 "3340" · versión 1.9.0

**TONAL LAB · diciembre de 2026**

AUGUR-5 ahora se ve como un instrumento: perillas, teclas y placas modeladas en 3D, bajo una misma luz, dentro de un gabinete con laterales. Además puedes escribir el valor exacto de cualquier perilla.

---

## Lo nuevo en 1.9.0

### El instrumento en 3D
Cada pieza se trazó con la misma cámara y las mismas luces:
- **Perillas.** El cuerpo es blanco satinado en WHITE, grafito en DARK y violeta metálico en NEON. Llevan tapa de metal cepillado y una línea pintada en el color de su sección. Una escala impresa marca el recorrido de cada una.
- **Teclas** con recorrido: la elegida baja y se enciende por dentro.
- **Placas.** Cada sección es una placa atornillada.
- **Fader LEVEL**, con escala impresa y tapa modelada.
- **El gabinete.** El encabezado va en un riel más alto y la franja de interpretación un escalón más abajo que el panel. A los lados, laterales de:
  - laca blanca en WHITE;
  - aluminio grafito en DARK;
  - anodizado violeta con un tubo de luz en NEON.

Nada se achica: el gabinete ocupa los márgenes que ya había, y el panel conserva su tamaño y su nitidez.

### El valor exacto
Clic derecho en una perilla, un fader o una cantidad de la matriz abre un campo con su valor. Escribe y pulsa **Enter**; **Esc** lo deja como estaba.
- **Frecuencias:** `1.2k` o `1.2 kHz` son 1200 Hz; `800` son 800 Hz.
- **Porcentajes:** `45` es 45 %.
- **Tiempos:** `0.5 s` o `500 ms`.
- **Niveles:** `-inf` baja un nivel del todo.
- **Opciones:** su nombre o el número que muestran; por ejemplo, `12` para 12 dB.

Tu DAW lo graba como un solo movimiento.

---

## Si vienes de 1.7

La versión 1.8.0 no salió para macOS, así que todo esto llega también con 1.9.0 (detalles en las notas de 1.8.0):
- **Interfaz nueva** en tres temas, **WHITE**, **DARK** y **NEON**: se elige en SETTINGS › DISPLAY o abajo a la derecha. Si usabas el skin NEON, abre en NEON; si usabas IMPERIAL, abre en DARK.
- **Ventana** de 75 a 200 % o **FIT TO THE SCREEN**; **REDUCE MOTION** y **SHOW PARAMETER IDS**.
- **Pantallas en 3D** para cada efecto de la pestaña FX y para AUGURY.
- **AUGURY sin saltos:** volar de un sonido a otro ya no distorsiona ni da clics.
- **Sesiones y racks de Ableton:**
  - un proyecto o un Instrument Rack guardado se lleva el sonido actual (preset, orden de efectos, escena de AUGURY);
  - un sonido recién cargado arranca desde el silencio.
- **El horizonte** muestra las notas que tocas, en su frecuencia.

---

## Compatibilidad

- **Tus proyectos y presets** abren igual: los parámetros, los presets y los packs no cambian.
- **El sonido no cambia** frente a 1.8.0. Frente a 1.7 solo cambia a mitad de un vuelo de AUGURY entre sonidos distintos; las esquinas suenan igual.
- **Los packs no cambian:** no hace falta reinstalarlos.
- **El instalador instala solo el plug-in.** Los packs se instalan aparte (ver abajo).

---

## Instalación

**Windows:** ejecuta `AUGUR-5 1.9.0 Setup (Windows x64).exe`. Instala:
- el VST3 en `C:\Program Files\Common Files\VST3`;
- la aplicación independiente.

Se instala encima de la versión anterior.

**macOS** (Apple Silicon e Intel, macOS 11 o posterior): abre `AUGUR-5 1.9.0 (macOS).pkg`. Instala el VST3, el Audio Unit (Logic Pro) y la aplicación.

La primera vez macOS lo bloquea porque el instalador todavía no está notarizado. Ve a **Ajustes del Sistema › Privacidad y seguridad › Abrir igualmente**.

Después de instalar, vuelve a escanear los plug-ins en tu DAW.

**Presets:** los 170 sonidos de fábrica van dentro del plug-in. Los packs (SUN ATLAS, Anthology Vol.1, AUSPICE y AUGURY Scenes) se instalan aparte desde el plug-in, en **SETTINGS › INSTALL PACK (.ZIP)**. Una librería que ya tengas instalada se queda donde está.
