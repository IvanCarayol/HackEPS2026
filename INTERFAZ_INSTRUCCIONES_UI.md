# Reglas para modificar la UI del reloj

Antes de cambiar la interfaz, lee [INTERFAZ_CONTEXTO_UI_RELOJ.md](../INTERFAZ_CONTEXTO_UI_RELOJ.md). Usa ese documento como contexto arquitectonico completo y esta lista como reglas obligatorias.

## Alcance

Este repositorio contiene:

- Firmware UI del reloj en `watch_chatbot/`.
- Pantalla AMOLED de 410 x 502 px.
- Backend Flask en `app.py` y agentes Python en `PedidoPienso/` y `Recordatorios/`.

La mayor parte de los cambios visuales se hacen en el firmware, no en el backend.

## Tipo de cambios esperados

Las modificaciones habituales son:

- Cambiar fondos, cabeceras, paneles, burbujas, bordes y colores de acento.
- Anadir una nueva pestaña, tarjeta o apartado.
- Anadir un boton con etiqueta y asociarlo a una accion existente o nueva.
- Anadir una opcion a Ajustes.
- Eliminar un boton que no aporta valor o que duplica una accion.
- Modificar textos, iconos, separaciones y distribucion de una pantalla.
- Crear una vista nueva utilizando `UiMode` y `renderCurrentUi()`.

Ante este tipo de cambios, preservar el estado y las acciones existentes salvo que el usuario indique expresamente lo contrario.

## Operacion: cambiar colores

Para colores de fondo o una paleta completa:

1. Comenzar por las funciones `uiColor*()` de `watch_ui.cpp`.
2. Reutilizar `RGB565_*` solo para estados o componentes puntuales.
3. Actualizar visualmente sin cambiar `UiMode`, `appState` ni variables de datos.
4. Comprobar contraste en inicio, chat, ajustes, Wi-Fi, calendario y recordatorios.

Para un fondo exclusivo de una pantalla, localizar su `gfx->fillScreen(...)` o `gfx->fillRect(...)` antes de modificar la paleta compartida.

## Operacion: anadir una pestaña o boton

Al anadir un control táctil:

1. Dibujar el control en `renderHomeScreen()`, `renderSettingsScreen()`, `render*Screen()` o `draw*()`.
2. Definir el rectangulo visual como constante cuando tenga sentido reutilizarlo.
3. Anadir el identificador del control al enum local correspondiente.
4. Actualizar `tileAt()` o la funcion tactil que interpreta las coordenadas.
5. Implementar la accion en `handleHomeTouch()`, `handleWifiUiTouch()` o `serviceWatchMemory()`.
6. Mantener el boton dentro de 410 x 502 px y fuera de cabecera, bateria y barra inferior.
7. Verificar que el control tiene una accion de navegacion o funcional clara.

En Ajustes se recomienda anadir primero el dibujo y las constantes de posicion en `watch_home.cpp`, y despues la accion correspondiente.

## Operacion: eliminar un boton

Antes de eliminar un control:

1. Confirmar que no es compartido por un gesto PWR, BOOT o una voz local.
2. Eliminar o ignorar solo su dibujo.
3. Eliminar su zona tactil para evitar toques muertos o acciones inesperadas.
4. Mantener intactas las funciones internas aunque quede una llamada sin uso, salvo que el usuario solicite limpiar el comportamiento tambien.
5. Recalcular espaciados cercanos sin dejar huecos tactiles fantasma.

No eliminar botones PWR o BOOT por motivos esteticos sin revisar `watch_runtime.cpp`, `watch_audio.cpp` y `watch_power_button.cpp`.

## Operacion: anadir una nueva vista

Si se necesita una pestaña independiente:

1. Anadir un valor semantico a `UiMode` si sera una pantalla persistente.
2. Definir su estado necesario en `watch_app.h` y `watch_app.cpp`.
3. Crear `renderNuevaVista()` o incorporarla en el renderizador responsable.
4. Anadir la rama correspondiente a `renderCurrentUi()`.
5. Anadir navegacion tactil o vocal.
6. Implementar el retorno al menu sin borrar estado ajeno.
7. Probar compatibilidad con recordatorios, bloqueo y botones laterales.

## Archivo responsable

- Inicio y ajustes: `watch_chatbot/watch_home.cpp`.
- Paleta, chat, estados, recordatorios y Wi-Fi: `watch_chatbot/watch_ui.cpp`.
- Calendario y pedidos: `watch_chatbot/watch_memory.cpp`.
- Navegacion y prioridades: `watch_chatbot/watch_runtime.cpp`.
- Estado global, modos y constantes: `watch_app.h` y `watch_app.cpp`.
- Conectividad y datos remotos: `watch_chatbot/watch_network.cpp`.
- Audio y respuestas: `watch_chatbot/watch_audio.cpp`.
- Tactil, bateria, brillo y suspension: `watch_chatbot/watch_hardware.cpp`.

No crear una nueva implementacion visual si existe una funcion `render*`, `draw*` o `show*` apropiada.

## Reglas de modificacion

1. Mantener la resolucion objetiva de 410 x 502 px y los margenes compatibles con el hardware actual.
2. Usar `gfx` y las funciones centralizadas de `watch_ui.cpp`.
3. Centralizar cambios de paleta en `uiColor*()` cuando sea posible.
4. No insertar colores, textos largos o coordenadas nuevas sin revisar las funciones que los usan.
5. Mantener sincronizadas las zonas dibujadas y las zonas tactiles.
6. Cuando se cambie un rectangulo, boton o tarjeta, actualizar su funcion `tileAt()` o su comprobacion tactil equivalente.
7. Mantener sincronizados `UiMode`, `renderCurrentUi()` y las funciones que cambian de modo.
8. Respetar `screenLocked`, `appState`, `reminderOverlay.visible` y `watchMemoryOpen()`.
9. No cambiar el backend para resolver un problema exclusivo de presentacion.
10. Separar cambios visuales de cambios funcionales: primero el dibujo, luego el flujo solo si el cambio lo exige.

## Cambios por area

### Inicio

Modificar `watch_home.cpp` y, solo si es necesario:

- Constantes `Tile*` y `Setting*`.
- `tileAt()`.
- `handleHomeTouch()`.
- `openLocalVoiceMenu()`.

### Chat

Modificar preferentemente `watch_ui.cpp` y las constantes `CHAT_*` de `watch_app.cpp`.

Mantener:

- Burbuja azul para mensajes de usuario.
- Burbuja verde para respuestas.
- Cabecera superior y barra inferior.
- Historial persistente y desplazamiento.
- Indicador de bateria.

### Wi-Fi

Modificar:

- `renderWiFiSelectionScreen()`.
- `renderWiFiPasswordScreen()`.
- `handleWifiUiTouch()`.
- Constantes `WIFI_*` solo para ajustes globales.

No borrar las credenciales ni el estado de seleccion durante cambios visuales.

### Calendario y pedidos

Modificar:

- `drawCalendar()` y `drawOrders()`.
- Zonas tactiles de `serviceWatchMemory()`.
- No cambiar el formato persistente salvo que se actualicen carga y guardado.

### Recordatorios

Mantener `drawReminderOverlay()` como overlay independiente.

El recordatorio debe continuar visible por encima de la pantalla activa y conservar los datos `reminderId`, `scheduledAt`, `text` y `tone`.

## Validacion obligatoria

Despues de cada cambio de UI, comprobar:

1. Que el codigo compila con el entorno Arduino existente.
2. Que `renderCurrentUi()` dibuja la pantalla modificada.
3. Que las coordenadas tactiles siguen correspondiendo al dibujo.
4. Que los textos largos se recortan o dividen correctamente.
5. Que no aparecen textos debajo de la bateria, cabecera o barra inferior.
6. Que el indicador de bateria conserva espacio suficiente.
7. Que el bloqueo de pantalla sigue funcionando.
8. Que los botones BOOT y PWR conservan sus acciones originales.
9. Que el cambio no elimina el historial, memoria local ni recordatorios.
10. Que no se introduce desbordamiento horizontal o vertical visible.

## Prioridad de ejecucion

Si hay varias zonas que pueden cambiarse:

1. Identificar el modulo responsable.
2. Leer las funciones de dibujo y tactil relacionadas.
3. Cambiar primero paleta, layout o componentes reutilizables.
4. Mantener las acciones existentes.
5. Verificar todas las pantallas afectadas por `renderCurrentUi()`.
