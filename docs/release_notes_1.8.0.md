# AUGUR-5 "3340" · versión 1.8.0

**TONAL LAB · diciembre de 2026**

AUGUR-5 estrena interfaz: un panel con profundidad y luz, en tres temas, con pantallas en 3D para cada efecto y para AUGURY. El horizonte ahora muestra las notas que tocas, y volar en AUGURY de un sonido a otro ya no distorsiona ni da saltos.

---

## Lo nuevo en 1.8.0

### Una interfaz nueva
Cada control es un objeto con luz propia: perillas con anillo de LEDs, teclas que se encienden por dentro y pantallas de vidrio. Elige el tema en **SETTINGS › DISPLAY** o abajo a la derecha:
- **WHITE**: cerámica blanca a la luz del día;
- **DARK**: grafito y un mar nocturno;
- **NEON**: vidrio negro con tubos de luz y un atardecer neón.

Todas las ventanas abiertas cambian a la vez y la elección se recuerda. Si en 1.7 usabas el skin NEON, AUGUR-5 abre en NEON; si usabas IMPERIAL, abre en DARK.

Además:
- el tamaño de la ventana va de 75 a 200 %, o se ajusta a la pantalla con **FIT TO THE SCREEN**;
- **REDUCE MOTION** calma las animaciones;
- **SHOW PARAMETER IDS** pone sobre cada control el nombre con el que tu DAW lo conoce, para automatizarlo o asignarlo a un control MIDI.

### Los efectos, en 3D
Cada efecto de la pestaña FX tiene su propia escena, que se mueve mientras el efecto está encendido:
- la onda de **DRIVE** saturándose;
- las líneas del **CHORUS** girando como hélices;
- el barrido del **PHASER** y del **FLANGER**;
- las repeticiones del **DELAY** como columnas de luz;
- la cinta del **TAPE ECHO** con sus cabezales;
- la caída de la **REVERB** como un relieve;
- la compresión del **BUS COMP** en el tiempo;
- las etapas del **FUZZ** como paneles de vidrio.

### AUGURY, en 3D y sin saltos
El campo del morph es ahora un terreno en perspectiva. Cada esquina con sonido levanta un faro tan alto como su peso en la mezcla, y un hilo de luz la une al ave.

Volar de un sonido a otro ya no distorsiona:
- un efecto que solo usa una de las esquinas entra o sale desvaneciéndose con sus propios ajustes (antes tomaba los ajustes del sonido donde estaba apagado, y en algunos vuelos el nivel saltaba 12 dB a mitad de camino);
- donde dos sonidos difieren en una forma de onda, una afinación o un tipo de efecto, esa parte baja un instante justo en el cambio, sin clic;
- los dos osciladores cambian en momentos distintos, así que siempre suena uno.

Las esquinas siguen siendo exactamente sus sonidos.

### Sesiones y racks de Ableton
- AUGUR-5 avisa al DAW cuando cambia algo que no es una perilla: el preset elegido, el orden de los efectos o la escena de AUGURY. Así un proyecto o un Instrument Rack guardado justo después se lleva el sonido actual.
- Un sonido cargado justo después de soltar una nota (un preset, un rack sobre una pista que acaba de sonar) arranca desde el silencio. Antes su primera nota podía empezar desde la cola de la anterior y sonar varios dB más fuerte con ataques lentos.

### El horizonte muestra las notas
El mar del horizonte sube sobre la frecuencia de cada nota, en el eje de Hz, en el instante en que suena, y se aleja hacia el fondo. Antes lo nuevo aparecía lejos y casi no se veía.

---

## Compatibilidad

- **Tus proyectos y presets** abren igual: los parámetros, los presets y los packs no cambian.
- **El sonido no cambia**, salvo en un caso: a mitad de un vuelo de AUGURY entre sonidos distintos. Sus esquinas suenan igual que antes.
- Los packs no cambian: no hace falta reinstalarlos.
- Los skins LIGHT e IMPERIAL de 1.7 se reemplazan por los temas WHITE, DARK y NEON.
- **El instalador ya no instala SUN ATLAS:** instala solo el plug-in. Los packs se instalan aparte (ver abajo).

---

## Instalación

**Windows**: ejecuta `AUGUR-5 1.8.0 Setup (Windows x64).exe`. Instala:
- el VST3 en `C:\Program Files\Common Files\VST3`;
- la aplicación independiente.

Se instala encima de la versión anterior.

**macOS** (Apple Silicon e Intel, macOS 11 o posterior): abre `AUGUR-5 1.8.0 (macOS).pkg`. Instala el VST3, el Audio Unit (Logic Pro) y la aplicación.

La primera vez macOS lo bloquea porque el instalador todavía no está notarizado. Ve a **Ajustes del Sistema › Privacidad y seguridad › Abrir igualmente**.

Después de instalar, vuelve a escanear los plug-ins en tu DAW.

**Presets:** los 170 sonidos de fábrica van dentro del plug-in. Los packs de presets (SUN ATLAS, Anthology Vol.1, AUSPICE, AUGURY Scenes) se instalan aparte, desde el plug-in: **SETTINGS › INSTALL PACK (.ZIP)**. Una librería que ya tengas instalada se queda donde está.
