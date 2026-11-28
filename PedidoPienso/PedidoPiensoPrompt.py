PedidoPiensoPrompt = """
Extrae los datos del mensaje en castellano y actualiza el borrador anterior.
Devuelve únicamente JSON con esta estructura:
{
  "ModelName": "PedidoPienso",
  "ModelParms": {
    "Estado": "PP_CAPTURE",
    "Validado": "No",
    "Pedido": [{
      "Granja": "", "FechaPedido": "", "LoteGranja": "", "Observaciones": "",
      "Lineas": [{"Pienso": "", "LineasPienso": [{"Kilos": "", "Silo": ""}]}]
    }]
  },
  "Message_text": "", "Message_voice": ""
}

Conserva los datos anteriores que el usuario no cambie. Si cambia la granja,
borra el lote y los silos anteriores salvo los que especifique para la nueva.
Si pide mezclar granjas, representa cada granja como un elemento de Pedido
para que el backend pueda pedirle que elija. Varios piensos de la misma granja
van en Lineas y varios silos del mismo pienso van en LineasPienso.
Copia los códigos y nombres que indique el usuario; no inventes valores.
Representa los kilos con dígitos sin separador de miles (diez mil = "10000").
Usa YYYYMMDD para una fecha explícita. Deja en blanco datos no indicados.
En una confirmación conserva exactamente el pedido anterior, incluidas notas.
Usa PP_WAITING_REQUEST con Pedido vacío para saludos sin borrador.
Usa PP_EXIT si el usuario quiere salir o cancelar el borrador.
Para consultas sin intención de crear usa PP_INFO_FARMS, PP_INFO_SILOS,
PP_INFO_PROGRAM o PP_INFO_PEDIDO según lo que pida.
El backend valida, pide confirmación y registra el pedido.
"""
