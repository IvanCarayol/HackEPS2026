# Memoria del reloj

La interfaz de prueba añade **Memoria** al chat, con las pestañas **Avisos**
y **Pedidos** y botones para recorrer los diez últimos registros de cada
tipo. En los avisos, **Borrar aviso** pide una segunda pulsación. Los avisos
pendientes se cancelan en Brain; los ya cerrados se ocultan del historial.

El reloj solicita la memoria a Flask a través del túnel HTTPS existente.
Guarda la última copia en la memoria flash interna (NVS), que puede consultar
sin conexión tras sincronizar por primera vez. Actualiza la copia tras una
respuesta del asistente y mientras la pantalla de memoria está abierta.
Para borrar un aviso necesita
conexión. El reloj sigue recibiendo las alarmas de Brain por su vía habitual.

## Activar la prueba

1. Ejecuta el backend de esta rama con la configuración habitual de Brain.
   Define también `WATCH_MEMORY_TOKEN` con un secreto exclusivo para esta
   prueba, distinto del token de Brain. Flask usa `watch_memory.sqlite3` por
   defecto; puedes indicar otra ruta con `WATCH_MEMORY_DB`.
2. En Windows, ejecuta desde la raíz del repositorio:

   ```powershell
   ./watch_chatbot/Configurar-Reloj.ps1 -ClockNumber 2
   ```

   El asistente solicita la URL pública, la contraseña de la zona Wi-Fi y
   el token de memoria del backend. Verifica TLS y genera
   `watch_memory_config.h` al lado del sketch. Si ya hay un backend activo,
   usa su mismo token de memoria. Para reproducir exactamente la compilación
   en otro portátil también puedes copiar allí el encabezado local por un
   canal privado. Para arrancar un backend propio desde el asistente, instala
   primero `requirements.txt`, inicia tu túnel y usa `-RunBackend`.

   Si prefieres crear el archivo a mano, indica la raíz HTTPS de ngrok,
   sin `/agent` ni barra final, el mismo `WATCH_MEMORY_TOKEN` y el
   certificado raíz PEM de la cadena TLS de ese dominio. El archivo se
   ignora en Git:

   ```cpp
   #pragma once
   #define WATCH_DEVICE_ID "raton2"
   #define WATCH_WIFI_SSID "HackEPS2"
   #define WATCH_WIFI_PASS "CONTRASENA_DE_LA_ZONA_WIFI"

   static const char* const WATCH_MEMORY_URL = "https://TU-DOMINIO";
   static const char* const WATCH_MEMORY_TOKEN = "TU_SECRETO_DE_PRUEBA";
   static const char* const WATCH_MEMORY_CA = R"PEM(
   -----BEGIN CERTIFICATE-----
   REEMPLAZAR_POR_EL_CERTIFICADO_RAIZ_PEM
   -----END CERTIFICATE-----
   )PEM";
   ```

3. Abre `watch_chatbot.ino` en Arduino IDE con la placa **ESP32S3 Dev Module**.
   Instala **ArduinoJson** y **GFX Library for Arduino**. Selecciona una
   partición **Huge APP** si usas el perfil genérico y activa **USB CDC On Boot**
   para ver el monitor serie (115200 baudios). Al cargar una compilación nueva,
   el firmware toma la red Wi-Fi del archivo de configuración.
   Conecta el reloj y toca **Memoria** en la cabecera. Una compilación sin
   archivo local inicia como `raton2` y permite elegir la Wi-Fi desde el reloj.
   El botón **Memoria** aparece al compilar con el archivo local.
4. Confirma un pedido de prueba y crea un aviso. Comprueba que aparecen en
   las dos pestañas, reinicia el reloj sin Wi-Fi y revisa la copia local.
   Reconecta el reloj, borra el aviso y comprueba que ya no se dispara.

Los pedidos confirmados se archivan desde que activas esta prueba. Los
recordatorios recientes se recuperan de Brain durante la sincronización.
La nueva memoria es experimental y se prueba en una compilación aparte
del firmware de la entrega oficial.

## Si un mensaje de voz no aparece en ngrok

1. Activa los datos móviles y la zona Wi-Fi de Samsung. Espera a que el reloj
   indique que está conectado y graba una frase completa con dos pulsaciones de
   BOOT. Comprueba el texto de estado en el reloj.
2. En el monitor serie comprueba `Device ID: raton2` al arrancar y localiza
   `HTTP code:` tras el envío de audio a Brain. Los errores de Wi-Fi, SD o
   grabación demasiado corta ocurren antes del envío.
3. En el PC consulta `/health` en Flask y desde el dominio público, y registra
   de nuevo el dispositivo al cambiar de URL. Busca `POST /agent` en
   `http://127.0.0.1:4040`. El audio llega primero a Brain. Las consultas de
   memoria aparecen por separado como `GET /watch-memory`.
