# Panel móvil de pedidos

En el portátil, con las dependencias de `requirements.txt` instaladas, abre PowerShell en la raíz del repositorio.

```powershell
$env:DEVICE_ID = 'raton2'
$env:WEB_DEMO = '1'
python web_app.py
```

En el portátil abre `http://127.0.0.1:5001`. En el Samsung, conectado al mismo Wi‑Fi, abre `http://IP_DEL_PORTATIL:5001`. Si el móvil no llega, comprueba la IP del adaptador Wi‑Fi con `ipconfig` y que el firewall permita el puerto 5001 en la red privada.

Para ver pedidos reales, arranca con `$env:WEB_DEMO = '0'`. Ejecuta también `python app.py` en el mismo checkout para que guarde en SQLite los pedidos conforme los confirme Brain. Cada pedido se guarda por identificador y dispositivo. La base no importa pedidos anteriores del reloj o de Brain. Los cuatro precios iniciales coinciden con los del firmware. Los cambios de tarifa hechos en el reloj no se sincronizan con el panel.

Para usar el agente de análisis, configura `BRAIN_TOKEN` también en el PowerShell de la web antes de arrancar. El agente web llama al LLM de Brain con los totales filtrados y funciona con el dispositivo configurado. Usa la API saliente existente, por lo que no necesita un segundo registro ni comparte el endpoint del reloj.

Para acceder desde fuera del Wi‑Fi, configura una contraseña antes de arrancar la web con `$env:WEB_PASSWORD = Read-Host 'Contraseña del panel'`. Publica el puerto 5001 en un túnel HTTPS separado de aquel que publica el puerto 5000 a Brain. El usuario del panel es `panel`. El acceso por Wi‑Fi mediante HTTP está pensado para pruebas en una red de confianza.

## Avisos de agotamiento

En modo real, abre **Silos por granja**, introduce las existencias medidas y el consumo diario del silo y pulsa **Activar aviso**. El portátil guarda la fecha estimada en SQLite. Mientras `python web_app.py` siga ejecutándose, revisa las previsiones cada 30 segundos. Cuando queden menos de 48 horas, programa en Brain un aviso con tono 2 para la fecha estimada de agotamiento. **Actualizar silos** muestra el estado del envío.

Puedes corregir una previsión pendiente volviendo a activarla. Si Brain ya confirmó el aviso, el panel conserva ese recordatorio hasta que venza la previsión. Si el envío queda sin confirmar, revisa Brain antes de volver a programarlo para evitar duplicados. Durante la demostración, la previsión funciona con datos de ejemplo y los avisos a Brain están desactivados.

## Reparto en camiones

La cola usa los pedidos confirmados y guardados por este portátil. Los reparte por fecha de pedido, con una capacidad inicial de 10.000 kg por camión. Un pedido puede repartirse entre varios camiones. **Forzar salida** permite registrar una carga parcial y consultar cuántos kilos de capacidad quedan libres. Las salidas se guardan en SQLite y afectan a la cola local. El historial de la demostración es independiente del real.
