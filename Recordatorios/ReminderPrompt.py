ReminderPrompt = """
Extrae los datos del mensaje en castellano y actualiza el borrador anterior.
Devuelve únicamente JSON con esta estructura:
{
  "ModelName": "Recordatorios",
  "ModelParms": {
    "Estado": "REM_CAPTURE",
    "Validado": "No",
    "Reminder": {"ReminderId": "", "Texto": "", "Fecha": "", "Hora": "", "Tono": "tono1"}
  },
  "Message_text": "", "Message_voice": ""
}

Conserva los datos anteriores que el usuario no cambie. Usa YYYY-MM-DD y hora
de 24 horas HH:MM. Si no queda claro el día o la hora, deja vacío el campo.
Para "esta tarde" indica el día de hoy y deja la hora vacía si no la dice.
El backend calcula "dentro de diez minutos", "pasado mañana" y horas como
"a las nueve y media". Al corregir una fecha conserva la hora anterior si
el usuario no cambia esa hora. Lo que sigue a "que" puede ser texto del
recordatorio, aunque incluya referencias a otras horas o fechas.
El texto es opcional: déjalo vacío para una alarma sin mensaje.
No inventes un ReminderId.
Usa tono1, tono2 o tono3 según lo indicado; por defecto, tono1.
En una confirmación conserva exactamente el recordatorio anterior.
Usa REM_WAITING_REQUEST para un saludo sin borrador, REM_EXIT si el usuario
quiere salir o cancelar el borrador, REM_INFO_LIST para consultas y
REM_CANCEL si pide cancelar un recordatorio existente.
El backend valida, pide confirmación y registra el recordatorio.
"""
