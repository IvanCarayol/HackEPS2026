# Prueba de escucha activa

1. En el inicio, abre **Ajustes** y toca **Entrenar Oye Capri**. Espera a que aparezca **Di Oye Capri (1/3)**.
   Di solo la frase y espera a que avance el contador. Repite para las otras
   dos muestras desde la distancia a la que llevarás el reloj.
2. Cuando **Escucha activa** indique **Activada**, vuelve al menú y prueba desde Chat, Calendario, Pedidos o con la
   pantalla apagada. Di **«Oye Capri»**, haz una pausa breve y espera a que el
   reloj muestre **Capri escucha. Habla ahora**. Di un comando. Cuando dejes de
   hablar, el reloj envía el WAV del comando a Brain por la ruta habitual.
3. En **Ajustes**, toca **Escucha activa** para activar o desactivar la
   detección. **Entrenar Oye Capri** sirve para repetir las muestras. Un toque
   corto en BOOT abre Chat y empieza una grabación desde cualquier pantalla.
   Otro toque corto envía la grabación. PWR cancela la grabación.
4. Prueba también **«Hola Capri»**, **«Oye Mario»** y conversación normal. El
   Monitor serie muestra las distancias `Capri DTW` para ajustar el detector
   con el micrófono real. Comprueba que un aviso suena aunque Capri esté activo.

El prototipo compara las características espectrales de cada frase con las
tres muestras de tu voz. Guarda el perfil y el estado de activación en dos
archivos alternos en la microSD. Si el reloj tenía un perfil válido en la
flash interna, lo carga e intenta migrarlo. Mientras escucha procesa el
micrófono en el reloj. Solo escribe un WAV y usa la red al grabar un comando.
La detección se suspende mientras se reproduce audio o se muestra un aviso.
BOOT puede interrumpir la reproducción y abrir una nueva grabación.

## Qué buscar en el Monitor serie

- Entrenamiento completo: `Capri: muestra 3/3`, seguido de
  `Capri: perfil guardado en SD`. Tras reiniciar debe aparecer
  `Capri: perfil cargado desde SD`.
- Frase reconocida: una línea `Capri DTW` que termina en `ACTIVACION`,
  seguida de `Grabacion iniciada`. Una línea que termina en `descartada`
  indica que la frase grabada quedó fuera de los límites de ese perfil.
- Envío de una petición normal: `Capri: peticion enviada por el flujo de Brain`,
  `Enviando WAV bytes:` y `HTTP code: 200`. Comprueba también que
  `X-Reply-Text` corresponde a una respuesta del agente. En el inspector
  de ngrok, el turno reenviado por Brain aparece como `POST /agent`.
- Grabación manual desde otra pantalla: `BOOT: abre Chat para grabar`
  y `Grabacion iniciada`.

La escucha es opcional y consume batería cuando queda activada, incluida la
espera con la pantalla apagada. El umbral es inicial y su fiabilidad con otras
voces y ruido de granja requiere pruebas en el reloj.

## Órdenes locales de menú

En **Ajustes → Comandos locales**, toca **Entrenar pendientes** o elige
una frase concreta para entrenarla o reentrenarla. Graba tres muestras de cada frase:
**Abrir wifi**, **Abrir chat**, **Abrir calendario**, **Abrir pedidos** y
**Abrir ajustes**. Cada perfil se guarda en la microSD al terminar sus tres
muestras. Puedes cancelar el entrenamiento y usar los comandos ya guardados.

Tras decir «Oye Capri», espera a que empiece la grabación y di una de las
frases. También puedes grabarla y terminarla con BOOT. Si hay una coincidencia
clara, el reloj abre la pantalla y el Monitor serie muestra
`Capri: comando local:`. Para probar sin conexión, apaga la zona Wi-Fi y
di **Abrir calendario** o **Abrir pedidos**. Una frase sin coincidencia
clara sigue el flujo habitual de Brain.

Si el reloj detecta una coincidencia local cercana o ambigua, pide que
repitas el comando en vez de enviar ese audio. Al probar BOOT puedes
grabar la orden sola, o decir **«Oye Capri»**, hacer una pausa breve y
decir la orden en la misma grabación.

### Gráficos de pedidos

Puedes abrir los dos gráficos desde **Pedidos → Gráficos**. Para hacerlo
por voz, entrena **«Gráfico de kilos»** y **«Gráfico de costes»** en
**Ajustes → Comandos locales**. El botón **Entrenar pendientes** conserva
los perfiles existentes y empieza por el primer comando que aún falta.

Configura los importes en **Ajustes → Precios por kilo**. Los precios son
estimaciones en EUR/kg y se guardan en el reloj. El gráfico rectangular distribuye los
kilos confirmados por código de pienso y las barras multiplican esos kilos
por el precio configurado. Los gráficos usan los pedidos guardados en el
reloj. Un pedido antiguo sin desglose verificable aparece en el recuento
de pedidos excluidos.
