const element = id => document.getElementById(id);
const farm = element("farm");
const month = element("month");
const number = new Intl.NumberFormat("es-ES", { maximumFractionDigits: 2 });
const money = new Intl.NumberFormat("es-ES", { style: "currency", currency: "EUR" });
const colors = ["#347455", "#c98137", "#527bb7", "#805e96", "#ad5965", "#6b813a"];
const signedMoney = new Intl.NumberFormat("es-ES", { style: "currency", currency: "EUR", signDisplay: "exceptZero" });
const scenarioFeed = element("scenario-feed");
const scenarioChange = element("scenario-change");
let currentData;

function add(parent, tag, text = "") {
  const node = document.createElement(tag);
  node.textContent = text;
  parent.append(node);
  return node;
}

let refreshVersion = 0;
function renderScenario() {
  const percent = Number(scenarioChange.value);
  element("scenario-percent").textContent = `${percent > 0 ? "+" : ""}${percent} %`;
  const feed = currentData?.feeds.find(item => item.feed === scenarioFeed.value && item.eur !== null);
  element("scenario-controls").disabled = !feed;
  if (!feed) {
    element("scenario-impact").textContent = "No hay pedidos con tarifa para simular este cambio.";
    return;
  }
  const delta = Math.round(feed.eur * percent) / 100;
  const coverage = currentData.unpriced_kg ? " · Solo kilos con tarifa" : "";
  element("scenario-impact").textContent =
    `Total simulado: ${money.format(currentData.eur + delta)} · Diferencia: ${signedMoney.format(delta)}${coverage}`;
}

async function refresh() {
  const version = ++refreshVersion;
  const filters = new URLSearchParams({ farm: farm.value, month: month.value });
  try {
    const response = await fetch("/api/orders?" + filters, { cache: "no-store" });
    if (!response.ok) throw new Error();
    const data = await response.json();
    if (version !== refreshVersion) return;
    const selection = farm.value;
    farm.replaceChildren(new Option("Todas", ""));
    for (const name of data.farms) farm.add(new Option(name, name));
    farm.value = selection;
    element("mode").textContent = data.demo ? "Datos de demostración" : "Pedidos confirmados en este portátil";
    element("count").textContent = number.format(data.orders.length);
    element("kg").textContent = number.format(data.kg);
    element("eur").textContent = data.kg > data.unpriced_kg ? money.format(data.eur) : "—";
    element("notice").textContent = data.unpriced_kg
      ? `${number.format(data.unpriced_kg)} kg sin tarifa disponible.`
      : data.orders.length ? "" : "No hay pedidos para estos filtros.";
    currentData = data;
    const previousFeed = scenarioFeed.value;
    scenarioFeed.replaceChildren(...data.feeds.filter(feed => feed.eur !== null).map(feed => new Option(feed.feed, feed.feed)));
    if (Array.from(scenarioFeed.options).some(option => option.value === previousFeed)) {
      scenarioFeed.value = previousFeed;
    } else {
      scenarioChange.value = 0;
    }
    renderScenario();
    for (const id of ["distribution", "legend", "costs", "history"]) element(id).replaceChildren();
    const maximum = Math.max(0, ...data.feeds.map(feed => feed.eur ?? 0));
    data.feeds.forEach((feed, index) => {
      const color = colors[index % colors.length];
      const percent = data.kg ? 100 * feed.kg / data.kg : 0;
      const segment = add(element("distribution"), "span");
      segment.style.width = percent + "%";
      segment.style.backgroundColor = color;
      const entry = add(element("legend"), "li");
      const label = add(entry, "div");
      add(label, "span").style.backgroundColor = color;
      label.append(feed.feed);
      add(entry, "strong", `${number.format(percent)} %`);
      add(entry, "small", `${number.format(feed.kg)} kg`);
      const cost = add(element("costs"), "div");
      cost.className = "cost-row";
      const caption = add(cost, "div");
      add(caption, "span", feed.feed);
      add(caption, "strong", feed.eur === null ? "Sin tarifa" : money.format(feed.eur));
      const track = add(cost, "div");
      track.className = "cost-track";
      track.setAttribute("aria-hidden", "true");
      const bar = add(track, "div");
      bar.className = "bar";
      bar.style.width = (maximum ? 100 * (feed.eur ?? 0) / maximum : 0) + "%";
      bar.style.backgroundColor = color;
    });
    for (const order of data.orders) {
      const row = add(element("history"), "tr");
      for (const value of [order.id, order.farm, order.date, number.format(order.kg)]) add(row, "td", value);
    }
  } catch {
    if (version === refreshVersion) {
      element("notice").textContent = "No se pudieron actualizar los pedidos.";
      currentData = undefined;
      renderScenario();
    }
  }
}

for (const filter of [farm, month]) filter.addEventListener("change", refresh);
element("refresh").addEventListener("click", refresh);
scenarioFeed.addEventListener("change", renderScenario);
scenarioChange.addEventListener("input", renderScenario);
element("analysis").addEventListener("submit", async event => {
  event.preventDefault();
  const button = event.submitter;
  button.disabled = true;
  element("answer").textContent = "Consultando…";
  try {
    const response = await fetch("/api/analysis", {
      method: "POST",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify({ question: element("question").value, farm: farm.value, month: month.value })
    });
    const data = await response.json();
    element("answer").textContent = data.answer ?? data.error ?? "No se recibió una respuesta.";
  } catch {
    element("answer").textContent = "No se pudo consultar al agente de análisis.";
  } finally {
    button.disabled = false;
  }
});
const siloFarm = element("silo-farm");
const siloRefresh = element("silo-refresh");
const dailyRates = new Map();
const forecastDays = new Intl.NumberFormat("es-ES", { maximumFractionDigits: 1 });

function timeRemaining(days) {
  if (days === 0) return "Agotado";
  if (days < 1 / 24) return "Menos de 1 hora";
  if (days < 1) return `${forecastDays.format(days * 24)} h`;
  return `${forecastDays.format(days)} días`;
}

function renderForecast(data) {
  const inputs = element("forecast-inputs");
  const summary = element("forecast-summary");
  inputs.replaceChildren();
  const rows = [];
  for (const silo of data.silos) {
    const row = add(inputs, "div");
    row.className = "forecast-row";
    let stockInput;
    if (!data.demo) {
      stockInput = add(add(row, "label", `Silo ${silo.id} · Existencias medidas (kg)`), "input");
      stockInput.type = "number";
      stockInput.min = "0";
      stockInput.max = silo.capacity_kg;
      stockInput.step = "any";
      stockInput.inputMode = "decimal";
      stockInput.addEventListener("input", update);
    }
    const label = add(row, "label", `Silo ${silo.id} · kg/día`);
    const input = add(label, "input");
    input.type = "number";
    input.min = "0";
    input.step = "any";
    input.inputMode = "decimal";
    const key = JSON.stringify([data.farm, silo.id]);
    input.value = dailyRates.get(key) ?? silo.daily_kg ?? "";
    const output = add(row, "strong");
    rows.push({ silo, input, output, stockInput });
    input.addEventListener("input", () => {
      if (input.validity.valid) dailyRates.set(key, input.value);
      update();
    });
    if (!data.demo) {
      const button = add(row, "button", "Activar aviso");
      const message = add(row, "p");
      message.setAttribute("role", "status");
      const descriptions = {
        pending: "Activado. Se enviará al quedar menos de 48 h.",
        sending: "Enviando a Brain.",
        uncertain: "Envío sin confirmar. Revisa los recordatorios de Brain.",
        expired: "La previsión venció antes del envío."
      };
      function showStatus(alert) {
        message.textContent = alert?.status === "scheduled"
          ? `En Brain · Aviso ${alert.reminder_id}`
          : descriptions[alert?.status] ?? "";
      }
      showStatus(data.alerts?.[silo.id]);
      button.addEventListener("click", async () => {
        if (!stockInput.validity.valid || !input.validity.valid
            || !(stockInput.valueAsNumber > 0 && input.valueAsNumber > 0)) {
          message.textContent = "Introduce existencias y consumo válidos.";
          return;
        }
        button.disabled = true;
        try {
          const response = await fetch("/api/silo-alerts", {
            method: "POST",
            headers: { "Content-Type": "application/json" },
            body: JSON.stringify({ farm: data.farm, silo: String(silo.id),
              stock: stockInput.valueAsNumber, daily: input.valueAsNumber })
          });
          const alert = await response.json();
          if (response.ok) showStatus(alert);
          else message.textContent = alert.error;
        } catch {
          message.textContent = "No se pudo comprobar la activación.";
        } finally {
          button.disabled = false;
        }
      });
    }
  }
  function update() {
    let earliest;
    let missing = 0;
    for (const { silo, input, output, stockInput } of rows) {
      const rate = input.valueAsNumber;
      const stock = stockInput
        ? (stockInput.validity.valid ? stockInput.valueAsNumber : NaN)
        : silo.stock_kg;
      let days;
      if (!Number.isFinite(stock)) output.textContent = "Indica las existencias";
      else if (stock === 0) days = 0;
      else if (input.validity.valid && rate > 0 && Number.isFinite(stock / rate)) days = stock / rate;
      else if (rate === 0) output.textContent = "Sin consumo previsto";
      else output.textContent = "Introduce un consumo válido";
      if (days === undefined) {
        if (!Number.isFinite(stock) || rate !== 0) missing++;
        continue;
      }
      output.textContent = timeRemaining(days);
      if (!earliest || days < earliest.days) earliest = { id: silo.id, days };
    }
    if (!earliest) {
      summary.textContent = missing ? "Faltan datos para estimar el agotamiento." : "Sin agotamiento previsto.";
    } else {
      const result = earliest.days === 0 ? "ya está vacío" : `se agotaría en ${timeRemaining(earliest.days)}`;
      summary.textContent = `Silo ${earliest.id} ${result}.${missing ? " Hay silos sin previsión." : ""}`;
    }
  }
  if (rows.length) update();
  else summary.textContent = "No hay silos para calcular la previsión.";
}

async function refreshSilos() {
  siloFarm.disabled = true;
  siloRefresh.disabled = true;
  const list = element("silo-list");
  const status = element("silo-status");
  list.replaceChildren();
  element("forecast-inputs").replaceChildren();
  element("forecast-summary").textContent = "";
  status.textContent = "Consultando silos…";
  try {
    const response = await fetch("/api/silos?" + new URLSearchParams({ farm: siloFarm.value }), { cache: "no-store" });
    const data = await response.json();
    if (!response.ok) throw new Error(data.error);
    siloFarm.replaceChildren(...data.farms.map(item => new Option(item.name, item.id)));
    siloFarm.value = data.farm;
    status.textContent = [
      data.demo ? "Niveles de demostración." : "Brain facilita la capacidad. Nivel actual sin datos.",
      data.silos.length ? "" : "No hay silos disponibles."
    ].filter(Boolean).join(" ");
    for (const silo of data.silos) {
      const card = add(list, "article");
      const capacity = `${number.format(silo.capacity_kg)} kg`;
      const known = silo.stock_kg !== null && silo.capacity_kg > 0;
      const level = known ? 100 * silo.stock_kg / silo.capacity_kg : 0;
      const drawing = add(card, "div");
      drawing.className = "silo-drawing";
      drawing.setAttribute("aria-hidden", "true");
      add(drawing, "div").className = "silo-roof";
      const tank = add(drawing, "div");
      tank.className = "silo-tank";
      add(tank, "div").style.height = level + "%";
      add(drawing, "div").className = "silo-legs";

      add(card, "h3", `Silo ${silo.id}`);
      if (!known) {
        card.dataset.level = "unknown";
        add(card, "p", `Capacidad: ${capacity} · Nivel desconocido`);
        continue;
      }
      const state = level === 0 ? "Vacío" : level === 100 ? "Lleno" : level <= 20 ? "Nivel bajo" : "Con existencias";
      add(card, "p", `${number.format(silo.stock_kg)} / ${capacity}`);
      card.dataset.level = level <= 20 ? "low" : level < 75 ? "mid" : "high";
      add(card, "strong", `${number.format(level)} % · ${state}`);
    }
    renderForecast(data);
  } catch (error) {
    status.textContent = error instanceof TypeError ? "No se pudieron cargar los silos." : error.message;
  } finally {
    siloFarm.disabled = !siloFarm.options.length;
    siloRefresh.disabled = false;
  }
}

siloFarm.addEventListener("change", refreshSilos);
siloRefresh.addEventListener("click", refreshSilos);

const dispatchRefresh = element("dispatch-refresh");
const dispatchTrucks = element("dispatch-trucks");
const dispatchStatus = element("dispatch-status");
const dispatchDate = new Intl.DateTimeFormat("es-ES", {
  dateStyle: "short", timeStyle: "short", timeZone: "Europe/Madrid"
});

async function refreshDispatch(truckId) {
  dispatchRefresh.disabled = true;
  for (const button of dispatchTrucks.querySelectorAll("button")) button.disabled = true;
  dispatchStatus.textContent = "";
  try {
    if (truckId) {
      const response = await fetch("/api/dispatch", {
        method: "POST",
        headers: { "Content-Type": "application/json" },
        body: JSON.stringify({ id: truckId })
      });
      const result = await response.json();
      dispatchStatus.textContent = response.ok ? "Salida registrada." : result.error;
    }
    const response = await fetch("/api/dispatch", { cache: "no-store" });
    if (!response.ok) throw new Error();
    const plan = await response.json();
    const pending = plan.trucks.reduce((sum, truck) => sum + truck.grams / 1000, 0);
    element("dispatch-summary").textContent =
      `${number.format(pending)} kg pendientes · ${number.format(plan.capacity_kg)} kg por camión${plan.demo ? " · Demostración" : ""}`;
    dispatchTrucks.replaceChildren();
    if (!plan.trucks.length) add(dispatchTrucks, "p", "No hay pedidos pendientes de salida.");
    for (const [index, truck] of plan.trucks.entries()) {
      const kg = truck.grams / 1000;
      const free = plan.capacity_kg - kg;
      const card = add(dispatchTrucks, "article");
      add(card, "h3", `Camión ${index + 1}`);
      const drawing = add(card, "div");
      drawing.className = "truck-drawing";
      drawing.setAttribute("aria-hidden", "true");
      const trailer = add(drawing, "div");
      trailer.className = "truck-trailer";
      add(trailer, "div").style.width = (100 * kg / plan.capacity_kg) + "%";
      add(drawing, "div").className = "truck-cab";
      add(drawing, "div").className = "truck-wheel truck-wheel-front";
      add(drawing, "div").className = "truck-wheel truck-wheel-back";
      add(card, "p", `${number.format(kg)} kg cargados · ${number.format(free)} kg libres`);
      const lines = add(card, "ul");
      for (const line of truck.lines) {
        const destination = line.silo == null ? line.farm : `${line.farm}, silo ${line.silo}`;
        add(lines, "li", `${destination} · ${line.feed} · ${number.format(line.grams / 1000)} kg · Pedido ${line.order}`);
      }
      const button = add(card, "button", free ? "Forzar salida" : "Registrar salida");
      button.addEventListener("click", () => {
        if (window.confirm(`¿Registrar la salida con ${number.format(kg)} kg de pienso?`)) refreshDispatch(truck.id);
      });
    }
    const sent = element("dispatch-sent");
    sent.replaceChildren();
    if (!plan.sent.length) add(sent, "li", "Aún no hay salidas registradas.");
    for (const truck of plan.sent) {
      add(sent, "li", `${dispatchDate.format(new Date(truck.sent_at))} · ${number.format(truck.grams / 1000)} kg · ${[...new Set(truck.lines.map(line => line.farm))].join(", ")}`);
    }
  } catch {
    dispatchStatus.textContent = "No se pudo actualizar el reparto. Comprueba el historial antes de repetir.";
  } finally {
    dispatchRefresh.disabled = false;
    for (const button of dispatchTrucks.querySelectorAll("button")) button.disabled = false;
  }
}

dispatchRefresh.addEventListener("click", () => refreshDispatch());
refresh();
refreshSilos();
refreshDispatch();
