# Memoria del reloj

**Memoria** tiene las pestañas **Avisos** y **Pedidos**. Cada pestaña conserva
hasta diez registros confirmados en la flash interna (NVS). Una vez guardados,
siguen disponibles después de reiniciar sin Wi-Fi. Las copias locales de la
versión anterior se pueden seguir consultando.

Cuando Brain confirma una creación, Flask añade un bloque versionado al
`reply`. Brain lo entrega en `X-Reply-Text`, en la misma respuesta que usa
el reloj para mostrar el chat. El firmware extrae los datos, los guarda por ID
y muestra el mensaje normal. `voice_reply` se mantiene separado para el audio.
El reloj sigue hablando exclusivamente con Brain.

Las alarmas usan las rutas habituales de Brain. **Ocultar del reloj**
elimina una entrada de la memoria local tras una segunda pulsación. Una
alarma futura sigue activa en Brain hasta que se cancele allí.

## Probarlo en raton2

1. Arranca Flask según la [guía de participantes](../GUIA_PARTICIPANTES.md).
   La URL de ngrok y el token de Brain se configuran en el PC que ejecuta
   Flask.
2. En el portátil de compilación, abre `watch_chatbot.ino` en Arduino IDE
   con la placa **ESP32S3 Dev Module**, USB CDC On Boot y la partición
   **Huge APP**. Instala **ArduinoJson** y **GFX Library for Arduino**.
   El firmware arranca como `raton2`. Puedes elegir la Wi-Fi en el reloj o
   preparar un encabezado privado con PowerShell desde la raíz del repositorio:

   ```powershell
   ./watch_chatbot/Configurar-Reloj.ps1 -ClockNumber 2
   ```

   El script genera `watch_device_config.h` y solo solicita la contraseña
   de la zona Wi-Fi. Un encabezado antiguo `watch_memory_config.h` sigue
   sirviendo para el ID y la Wi-Fi.
3. Crea y confirma un pedido y un recordatorio mientras hay Wi-Fi. Abre
   **Memoria** y comprueba sus IDs y fechas. Apaga la zona Wi-Fi, reinicia el
   reloj y abre ambas pestañas. Evita borrar la flash completa al desplegar
   si quieres conservar los registros ya guardados.
4. Si un mensaje de voz no aparece en ngrok, comprueba en el Monitor serie
   a 115200 baudios `Device ID: raton2` y `HTTP code:`. En el inspector de
   ngrok aparecerán los `POST /agent` que Brain reenvíe.
