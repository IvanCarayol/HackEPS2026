# Contexto de la interfaz del reloj

Este documento describe el comportamiento y la responsabilidad de los archivos del proyecto relacionados con la interfaz del reloj. Su objetivo es servir como contexto para modificaciones visuales guiadas por conversacion.

No confundir:

- UI: representa y organiza la informacion en pantalla.
- Runtime: decide que pantalla activa y coordina botones, tactil, red y audio.
- Hardware: configura pantalla, tactil, bateria y energia.
- Backend: devuelve texto, audio y datos de recordatorios o pedidos.

## Arquitectura general

El flujo principal es:

```text
watch_chatbot.ino
  -> watch_runtime.cpp
  -> watch_app.cpp / watch_app.h
  -> render de la pantalla actual
       - watch_home.cpp
       - watch_ui.cpp
       - watch_memory.cpp
  -> respuesta tactil o de botones
  -> watch_network.cpp / watch_audio.cpp
```

El estado global compartido se declara en `watch_app.h` y se define principalmente en `watch_app.cpp`.

Los modos principales son:

- `UI_MODE_HOME`: inicio con reloj y cuatro accesos.
- `UI_MODE_SETTINGS`: ajustes de escucha por voz.
- `UI_MODE_CHAT`: conversacion y grabacion.
- `UI_MODE_WIFI_LIST`: seleccion de red Wi-Fi.
- `UI_MODE_WIFI_PASSWORD`: teclado de contrasena.

Los estados principales de la aplicacion son:

- `STATE_IDLE`: sin grabacion activa.
- `STATE_RECORDING`: grabando audio.
- `STATE_UPLOADING`: enviando el WAV al servidor.

## Mapa rapido de la UI

| Necesidad | Archivo principal |
|---|---|
| Paleta de colores y estilos generales | `watch_chatbot/watch_ui.cpp` |
| Diseno del inicio y ajustes | `watch_chatbot/watch_home.cpp` |
| Chat, burbujas, estado y recordatorios | `watch_chatbot/watch_ui.cpp` |
| Calendario y pedidos guardados | `watch_chatbot/watch_memory.cpp` |
| Seleccion y teclado Wi-Fi | `watch_chatbot/watch_ui.cpp` |
| Coordenadas y tactil | `watch_chatbot/watch_home.cpp`, `watch_hardware.cpp`, `watch_ui.cpp` |
| Estado de bateria y brillo | `watch_chatbot/watch_hardware.cpp` |
| Navegacion general | `watch_chatbot/watch_runtime.cpp` |
| Constantes de dimensiones y colores basicos | `watch_chatbot/watch_app.cpp`, `watch_chatbot/watch_app.h` |

# Archivos del firmware

## `watch_chatbot/watch_chatbot.ino`

Es el punto de entrada de Arduino.

- `setup()` llama a `initializeWatchApplication()`.
- `loop()` llama continuamente a `runWatchApplicationLoop()`.

No contiene logica visual propia. La logica de arranque y el bucle deben mantenerse en los modulos separados.

## `watch_chatbot/watch_app.h`

Es el archivo central de tipos, constantes compartidas y declaraciones.

Contiene:

- Configuracion compartida de pantalla, tactil, audio, Wi-Fi y chat.
- Enumeraciones `AppState`, `UiMode` y `LocalVoiceMenu`.
- Estado global como `uiMode`, `appState`, historial, bateria, recordatorio activo y credenciales Wi-Fi.
- Objetos globales como `gfx`, `amoled`, `i2s`, `Preferences` y el puerto serial.
- Declaraciones de las funciones visuales y de hardware.

Es la interfaz interna entre los distintos archivos `.cpp`. Antes de cambiar el nombre o tipo de una variable compartida, hay que localizar todas sus referencias.

Reglas utiles:

- Cambios en constantes generales pueden afectar varias pantallas.
- `UiMode` determina la pantalla principal.
- `appState` determina si se puede grabar, subir o navegar.
- `gfx` es el objeto que realiza todas las operaciones visuales.

## `watch_chatbot/watch_app.cpp`

Define los objetos reales y la mayor parte de la configuracion central.

Contenido relevante:

- Inicializacion de la pantalla AMOLED y el bus QSPI.
- ID del dispositivo.
- URL del servidor.
- Identificadores de rutas para recordatorios.
- Pines de botones y audio.
- Resolucion y constantes de layout del chat.
- Dimensiones del indicador de bateria.
- Parametros de tactil.
- Timeouts de suspension y brillo.
- Constantes de configuracion Wi-Fi.
- Estado mutable inicial del reloj.
- Implementacion del debounce de los botones fisicos.

Configuracion local:

- Puede incluir `watch_device_config.h` para ID, SSID y contrasena.
- Puede incluir `watch_memory_config.h`.
- Si faltan esas constantes, usa valores por defecto definidos en el propio archivo.

Para cambios visuales globales conviene distinguir:

- Resolucion y hardware: inicio del archivo.
- Dimensiones del chat: constantes `CHAT_*`.
- Dimensiones de Wi-Fi: constantes `WIFI_*`.
- Brillo y tiempos de pantalla: constantes `SCREEN_*`, `DISPLAY_*` y `DEEP_SLEEP_*`.

## `watch_chatbot/watch_ui.cpp`

Es el archivo visual mas importante. Implementa las funciones de dibujo reutilizables y la mayor parte de las pantallas.

### Paleta

Define las funciones:

- `uiColorBackground()`
- `uiColorHeader()`
- `uiColorPanel()`
- `uiColorUserBubble()`
- `uiColorReplyBubble()`
- `uiColorBubbleShadow()`
- `uiColorAccentBlue()`
- `uiColorAccentPink()`
- `uiColorMutedText()`

Cambiar estas funciones modifica la paleta compartida sin tener que reemplazar colores por todas las pantallas.

### Texto

Incluye:

- Configuracion de zona horaria y reloj.
- Sanitizacion y conversion de texto Unicode para la fuente nativa.
- Decoracion visual de acentos y caracteres especiales.
- Configuracion de tamanos y colores de fuente.
- Division de texto largo en varias lineas.
- Medicion y recorte de texto.

Las funciones principales son `printUiText()`, `sanitizeDisplayText()`, `useUiTextStyle()` y `splitTextIntoLines()`.

### Componentes comunes

- Indicador de bateria: `drawBatteryIndicator()`.
- Texto centrado: `drawCenteredLine()`.
- Mensaje temporal a pantalla completa: `showMessage()`.
- Barra inferior de estado: `drawStatusBar()`.
- Boton Menu: se delega visualmente en `watch_home.cpp`.

### Chat

La pantalla del chat se compone de:

- Fondo plano y cabecera.
- Burbuja azul para mensajes del usuario.
- Burbuja verde para respuestas.
- Historial persistente.
- Barra inferior de estado.
- Indicador de bateria.
- Desplazamiento tactil.
- Overlay de recordatorio.

Funciones clave:

- `addChatMessage()`: anade mensajes al array.
- `saveChatHistory()` y `loadChatHistory()`: persisten el historial con preferencias.
- `clearChatHistory()`: borra el historial.
- `scrollChatBy()`: desplaza el chat.
- `drawChatMessages()`: pinta las burbujas.
- `renderChatScreen()`: compone la pantalla completa.

El historial guarda hasta `CHAT_HISTORY_MAX` mensajes.

### Recordatorios

`drawReminderOverlay()` pinta una ventana emergente sobre la pantalla actual:

- Panel central.
- Texto.
- Fecha y hora.
- Estado y boton PWR.

El recordatorio reemplaza visualmente la pantalla activa mientras esta visible.

### Wi-Fi

Este archivo contiene ambas pantallas:

- `renderWiFiSelectionScreen()`: redes, senal y acciones.
- `renderWiFiPasswordScreen()`: SSID, contrasena enmascarada y teclado.
- `handleWifiUiTouch()`: interpreta pulsaciones dentro de la seleccion y el teclado.
- `startWiFiSelection()`: abre la vista.
- `connectSelectedWifi()`: conecta y vuelve a la pantalla correspondiente.

No conviene mezclar red y renderizado: el dibujo pertenece aqui, mientras que las conexiones y escaneos se coordinan desde `watch_network.cpp`.

### Enrutador visual

`renderCurrentUi()` decide que pantalla pintar segun `uiMode`:

- Wi-Fi.
- Ajustes.
- Inicio o memoria.
- Chat.

Es el punto central para incorporar un nuevo modo o una nueva pantalla.

## `watch_chatbot/watch_home.cpp`

Contiene el menu principal y sus eventos tactiles.

Pantallas:

- Inicio: titulo, reloj, bateria, cuatro tarjetas y boton Ajustes.
- Ajustes: escucha activa, entrenamiento del despertador y entrenamiento de comandos.

Tarjetas principales:

- Wi-Fi.
- Chat.
- Calendario.
- Pedidos.

Funciones clave:

- `renderHomeScreen()`: pinta el inicio.
- `renderSettingsScreen()`: pinta ajustes.
- `drawHomeClock()`: pinta el reloj grande.
- `drawHomeBackButton()`: pinta el boton Menu.
- `tileAt()`: convierte coordenadas tactiles en controles.
- `handleHomeTouch()`: convierte una pulsacion en navegacion o accion.
- `openLocalVoiceMenu()`: abre una pantalla desde voz o tactil.
- `showHomeMenu()`: vuelve al inicio y limpia memoria temporal de UI.

Las posiciones tactiles deben mantenerse sincronizadas con las posiciones dibujadas. Si se cambian coordenadas visuales, hay que actualizar `tileAt()` y los bloques de `TileTop`, `TileHeight`, `SettingsTop`, `SettingToggleTop`, etc.

## `watch_chatbot/watch_memory.cpp`

Gestiona las pantallas locales de calendario y pedidos.

### Datos

Guarda hasta 10 entradas por tipo:

- Recordatorios.
- Pedidos.

Almacenamiento:

- Archivos SD dobles: `/watch-memory-a.json` y `/watch-memory-b.json`.
- Copia de seguridad en `Preferences` si la SD no esta disponible.
- Usa una revision para conservar la instantanea mas reciente.

### Calendario

`drawCalendar()` pinta:

- Mes y ano.
- Flechas de mes.
- Dias de la semana.
- Dias del mes.
- Puntos para dias con recordatorio.
- Detalle del recordatorio seleccionado.
- Acciones para ocultar recordatorios.

`serviceWatchMemory()` interpreta tactil sobre esas zonas.

### Pedidos

`drawOrders()` pinta:

- Identificador del pedido.
- Granja y lote.
- Kilos y fecha.
- Lineas del pedido.
- Navegacion entre pedidos.

### Integracion con respuestas

`consumeWatchMemoryReply()` busca el marcador especial `\n[[MEM1:` al final de una respuesta de servidor.

Reconoce:

- Recordatorio creado.
- Pedido creado.

Ese contenido se convierte en entradas locales y se dibuja en Calendario o Pedidos.

## `watch_chatbot/watch_network.cpp`

Gestiona conectividad y recordatorios de servidor.

Funciones principales:

- `startWiFiBackground()`: inicia una conexion sin bloqueo.
- `serviceBackgroundWiFi()`: mantiene sincronizada la hora.
- `connectWiFi()`: realiza una conexion con espera.
- `ensureWiFiConnected()`: abre el flujo de conexion.
- `serverBaseUrl()` y `buildServerUrl()`: construyen URLs.
- `fetchPendingReminder()`: consulta recordatorios pendientes.
- `showReminderOverlay()`: activa el overlay visual.
- `dismissReminderOverlay()`: cierre visual y accion al servidor.
- `pollReminderIfNeeded()`: consulta periodicamente.

Los cambios visuales de un recordatorio deben hacerse principalmente en `watch_ui.cpp`; los datos y el flujo de red siguen aqui.

## `watch_chatbot/watch_audio.cpp`

Gestiona microfono, altavoz, grabacion, WAV, subida HTTP y reproduccion.

Responsabilidades:

- Inicializar ES7210 o ES8311.
- Detectar el codec disponible.
- Crear un archivo de grabacion WAV en la SD.
- Capturar fragmentos PCM.
- Gestionar la duracion minima de grabacion.
- Subir el WAV al servidor.
- Recibir texto, JSON o audio.
- Guardar la respuesta TTS como `/reply_audio.wav`.
- Reproducir mensajes y tonos.
- Cambiar volumen mediante pulsaciones largas.

Etapas visibles para la UI:

- Grabando.
- Enviando audio.
- Audio enviado.
- Reproduciendo respuesta.
- Errores de SD, microfono o red.

`processCompletedUpload()` actualiza la UI y el historial del chat tras la respuesta. `consumeWatchMemoryReply()` consume los metadatos locales de pedidos y recordatorios.

## `watch_chatbot/watch_runtime.cpp`

Es el coordinador principal del bucle de aplicacion.

Se encarga de:

- Inicializar pantalla, tactil, Wi-Fi, historial y perfil de voz.
- Controlar el bloqueo de pantalla.
- Detectar pulsaciones BOOT y PWR.
- Gestionar grabacion rapida fuera del chat.
- Dar prioridad a recordatorios.
- Borrar el historial con la combinacion de botones.
- Navegar entre chat, memoria y menus.
- Aplicar suspensiones y ahorro de energia.

Es donde se detectan las prioridades entre estados. Por ejemplo:

1. Botones bloqueados al despertar.
2. Pantalla bloqueada.
3. Overlay de recordatorio.
4. Memoria local abierta.
5. Menu o ajustes.
6. Chat.

No conviene introducir logica visual directamente aqui si ya existe una funcion `render*`.

## `watch_chatbot/watch_hardware.cpp`

Gestiona hardware compartido que puede afectar la UI.

Funciones principales:

- Brillo activo y tenue.
- Encendido y apagado de la pantalla AMOLED.
- Bloqueo, desbloqueo y suspension profunda.
- Apagado parcial de perifericos inactivos.
- Interaccion con el bus I2C.
- Lectura de bateria y carga.
- Inicializacion y lectura del tactil.
- Desplazamiento tactil.

El indicador de bateria consume el resultado de `updateBatteryStatus()`.

Los cambios en brillo o apagado pueden cambiar el comportamiento esperado de toda la UI.

## `watch_chatbot/watch_power_button.cpp`

Implementa el boton PWR mediante el controlador de energia AXP2101.

- Registra pulsacion y liberacion.
- Mantiene compatibilidad entre distintos estados.
- Permite distinguir una pulsacion larga.
- Proporciona eventos a `powerButton`.

No pinta directamente la UI, pero controla cierres, grabaciones, volumen y acceso a memoria.

## `watch_chatbot/watch_capri.cpp`

Implementa el asistente local “Oye, Capri” y el reconocimiento de comandos sin servidor.

Incluye:

- Perfil de voz de activacion.
- Entrenamiento del despertador.
- Entrenamiento de comandos locales.
- Reconocimiento por energia y muestreo de voz.
- Apertura local de Wi-Fi, chat, calendario, pedidos y ajustes.
- Reconocimiento mientras se graba un comando.

Puede cambiar `uiMode`, abrir pantallas o iniciar grabaciones. Las modificaciones visuales derivadas se deben implementar en `watch_home.cpp` y `watch_ui.cpp`.

## `watch_chatbot/pin_config.h`

Define el hardware fisico:

- Pines QSPI del panel.
- Dimensiones del LCD: 410 x 502.
- Pines I2C de tactil.
- Pines de la tarjeta SD.
- Chip de energia AXP2101.

El layout visual esta pensado para esta resolucion. Cambiarla puede requerir ajustes de coordenadas, no solo constantes.

## `watch_chatbot/Configurar-Reloj.ps1`

Genera `watch_device_config.h` localmente.

Define:

- ID de dispositivo: `ratonN`.
- SSID local.
- Contraseña Wi-Fi.

No modifica la interfaz, pero influye en textos mostrados en la pantalla Wi-Fi y en la identificacion del reloj.

## `watch_chatbot/es7210.h`, `es7210.c` y `es8311.h`, `es8311.c`

Son controladores de codificadores de audio.

- ES7210: entrada de microfono.
- ES8311: entrada y salida de audio.
- `es8311_reg.h`: registros del codec ES8311.

No modifican directamente la UI. Su resultado afecta a estado de grabacion, reproduccion y errores mostrados.

## `watch_chatbot/FreeSansBold10pt7b.h`

Contiene una fuente GFX. La implementacion actual usa principalmente la fuente nativa de Arduino GFX y utilidades propias para caracteres especiales. Antes de usarla hay que verificar si esta integrada en el flujo real de `watch_ui.cpp`.

# Archivos auxiliares del backend

La interfaz del reloj tambien recibe contenido generado por estos archivos Python.

## `app.py`

Es el servidor Flask que recibe el WAV y devuelve respuestas.

Responsabilidades relacionadas con UI:

- `/health`: estado del servicio.
- `/register`: registro del dispositivo.
- `/agent`: recibe texto o seleccion de agente y devuelve `reply`, `voice_reply` y estado.

Las respuestas que llegan al reloj pueden definir:

- Texto mostrado en la burbuja de respuesta.
- Texto convertido a voz.
- Estado persistente del agente.
- Marcadores especiales para pedidos y recordatorios.

## `PedidoPienso/PedidoPiensoAgent.py`

Construye el texto de resultados y confirmaciones sobre pedidos de pienso.

Los campos finales usados por el reloj son principalmente:

- `Message_text`.
- `Message_voice`.
- `reply`.
- Datos guardados para memoria local mediante el marcador `MEM1`.

## `Recordatorios/ReminderAgent.py`

Construye el texto y estado de recordatorios.

Los campos finales usados por el reloj son:

- `Message_text`.
- `Message_voice`.
- `reply`.
- Datos guardados para calendario mediante el marcador `MEM1`.

## Prompts y reglas de agentes

- `PedidoPienso/PedidoPiensoPrompt.py`
- `PedidoPienso/PedidoPiensoAgent.py`
- `PedidoPienso/order_rules.py`
- `Recordatorios/ReminderPrompt.py`
- `Recordatorios/ReminderAgent.py`

Definen el lenguaje de las respuestas funcionales. Cambiar la redaccion puede modificar directamente el alto y ajuste de las burbujas del chat.

# Configuracion visual recomendada

## Para cambiar una paleta

Modificar primero:

1. `uiColorBackground()`
2. `uiColorHeader()`
3. `uiColorPanel()`
4. `uiColorUserBubble()`
5. `uiColorReplyBubble()`
6. Colores de acento.

No hace falta buscar todos los usos si el cambio pertenece a la paleta central.

## Para cambiar el inicio

Modificar:

- Diseno: `watch_home.cpp`.
- Coordenadas tactiles: `tileAt()` dentro de `watch_home.cpp`.
- Constantes de posicion: bloque superior de `watch_home.cpp`.
- Estado de navegacion: `UiMode` y `openLocalVoiceMenu()`.

## Para cambiar el chat

Modificar:

- Colores y burbujas: `watch_ui.cpp`.
- Ancho y alto de burbuja: constantes `CHAT_*` en `watch_app.cpp`.
- Separacion del historial: `CHAT_LINE_HEIGHT`, `CHAT_BUBBLE_PADDING_Y`.
- Margenes laterales: `CHAT_BUBBLE_SIDE_MARGIN`.
- Area visible: `CHAT_AREA_TOP` y `CHAT_AREA_BOTTOM_MARGIN`.

## Para cambiar Wi-Fi

Modificar:

- Representacion: `renderWiFiSelectionScreen()` y `renderWiFiPasswordScreen()`.
- Gestos: `handleWifiUiTouch()`.
- Posiciones: constantes `WIFI_*` en `watch_app.cpp`.
- Estados y datos: `watch_ui.cpp` y `watch_network.cpp`.

## Para cambiar calendario o pedidos

Modificar:

- Dibujado: `drawCalendar()` y `drawOrders()`.
- Zonas tactiles: `serviceWatchMemory()`.
- Datos: `remember()`, `loadSnapshot()` y `saveSnapshot()`.

# Puntos a comprobar al modificar la UI

Antes de completar una modificacion visual conviene comprobar:

1. Que las coordenadas tactiles coinciden con los nuevos rectangulos dibujados.
2. Que `renderCurrentUi()` conoce el nuevo modo o rama.
3. Que textos largos siguen dentro de los limites de pantalla.
4. Que los colores mantienen contraste sobre el fondo oscuro.
5. Que el indicador de bateria no tapa titulo ni botones.
6. Que los recordatorios siguen visibles sobre el modo activo.
7. Que la nueva pantalla respeta `screenLocked`.
8. Que el nuevo layout sigue funcionando con 410 x 502 px.
9. Que no se borran mensajes o estados al volver al menu.
10. Que las pulsaciones largas y el boton PWR conservan su comportamiento.
