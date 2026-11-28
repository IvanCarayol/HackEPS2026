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
de 24 horas HH:MM. Para "mañana" o "dentro de X minutos" usa la fecha y hora
actuales incluidas en el mensaje de sistema. Si no queda claro el día o la
hora, deja vacío ese campo para que el backend lo pida. El texto es opcional:
déjalo vacío para una alarma sin mensaje. No inventes un ReminderId.
Usa tono1, tono2 o tono3 según lo indicado; por defecto, tono1.
En una confirmación conserva exactamente el recordatorio anterior.
Usa REM_WAITING_REQUEST para un saludo sin borrador, REM_EXIT si el usuario
quiere salir o cancelar el borrador, REM_INFO_LIST para consultas y
REM_CANCEL si pide cancelar un recordatorio existente.
El backend valida, pide confirmación y registra el recordatorio.
"""
