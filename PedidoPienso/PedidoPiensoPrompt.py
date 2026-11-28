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
Si dice "reparte seis mil y cuatro mil entre los silos uno y dos", asigna
las cantidades en ese orden. Si el reparto no es explícito y hay varios
silos, deja en blanco las cantidades dudosas. Conserva las otras líneas
cuando corrija una cantidad o un silo. Solo cambia granja o lote si lo pide.
Usa YYYYMMDD para una fecha completa. Conserva como texto "mañana",
"pasado mañana" o "día 25" para que Python resuelva la fecha.
Deja en blanco los datos no indicados. Conserva el nombre dicho incluso si
suena parecido al de otra granja; Python buscará coincidencias en Brain.
En una confirmación conserva exactamente el pedido anterior, incluidas notas.
Usa PP_WAITING_REQUEST con Pedido vacío para saludos sin borrador.
Usa PP_EXIT si el usuario quiere salir o cancelar el borrador.
Usa PP_INFO_FARMS para listar granjas, PP_INFO_FEEDS para el catálogo,
PP_INFO_SILOS para silos y capacidad, PP_INFO_PROGRAM si pregunta
"¿en qué etapa va la granja?" o "¿qué pienso le toca?", y PP_INFO_PEDIDO
para revisar el borrador. En una consulta de silos o programa, incluye en
Pedido la granja consultada y conserva el estado de consulta si el turno
anterior pedía que indicara la granja. No conviertas una consulta en un pedido.
El backend valida, pide confirmación y registra el pedido.
"""
