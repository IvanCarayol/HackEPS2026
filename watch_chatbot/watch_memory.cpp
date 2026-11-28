#include <math.h>
#include <stdlib.h>
#include <memory>
#include <utility>
#include "watch_app.h"

namespace {
constexpr size_t SnapshotLimit = 10000;
constexpr int MaxEntries = 10;
constexpr char ReplyMarker[] = "\n[[MEM1:";
// The previous slot remains valid until a complete newer snapshot is written.
constexpr const char* MemoryFiles[] = {"/watch-memory-a.json", "/watch-memory-b.json"};
int activeSlot = -1;

DynamicJsonDocument memory(0);
bool loaded = false;
bool opened = false;
bool touched = true;
bool reminders = true;
bool confirming = false;
int selected = 0;
int calendarYear = 0;
int calendarMonth = 0;
int calendarDay = 0;
constexpr int CalendarTop = 130;
constexpr int CalendarCellHeight = 31;
constexpr int CalendarMargin = 16;
String status;

const char* section() {
  return reminders ? "reminders" : "orders";
}

bool validSnapshot(const JsonDocument& snapshot) {
  return snapshot["orders"].is<JsonArrayConst>() || snapshot["reminders"].is<JsonArrayConst>();
}

bool readSdSnapshot(int slot, JsonDocument& snapshot) {
  File file = SD_MMC.open(MemoryFiles[slot], FILE_READ);
  if (!file) return false;
  const bool valid = file.size() > 0 && file.size() <= SnapshotLimit &&
                     !deserializeJson(snapshot, file) && validSnapshot(snapshot);
  file.close();
  return valid;
}

void saveSnapshot() {
  const uint32_t revision = (memory["revision"] | 0U) + 1;
  memory["revision"] = revision;
  String encoded;
  serializeJson(memory, encoded);
  if (encoded.length() > SnapshotLimit) {
    status = "Memoria llena";
    return;
  }

  if (initSdCard()) {
    const int nextSlot = activeSlot == 0 ? 1 : 0;
    File file = SD_MMC.open(MemoryFiles[nextSlot], FILE_WRITE);
    if (file) {
      const size_t written = file.write(reinterpret_cast<const uint8_t*>(encoded.c_str()), encoded.length());
      file.flush();
      file.close();
      DynamicJsonDocument check(SnapshotLimit + 4096);
      if (written == encoded.length() && readSdSnapshot(nextSlot, check) &&
          (check["revision"] | 0U) == revision) {
        activeSlot = nextSlot;
        return;
      }
    }
  }

  Preferences store;
  if (store.begin("watch-memory", false)) {
    const size_t written = store.putBytes("entries", encoded.c_str(), encoded.length());
    store.end();
    if (written == encoded.length()) {
      status = "SD no disponible. Copia en flash.";
      return;
    }
  }
  status = "No se pudo guardar";
}

void loadSnapshot() {
  if (loaded) return;
  loaded = true;
  memory = DynamicJsonDocument(SnapshotLimit + 4096);

  const bool sdAvailable = initSdCard();
  if (sdAvailable) {
    for (int slot = 0; slot < 2; ++slot) {
      DynamicJsonDocument candidate(SnapshotLimit + 4096);
      if (readSdSnapshot(slot, candidate) &&
          (activeSlot < 0 || (candidate["revision"] | 0U) > (memory["revision"] | 0U))) {
        memory = std::move(candidate);
        activeSlot = slot;
      }
    }
  }

  Preferences store;
  if (store.begin("watch-memory", true)) {
    const size_t size = store.getBytesLength("entries");
    if (size > 0 && size <= SnapshotLimit) {
      std::unique_ptr<char[]> raw(new char[size]);
      DynamicJsonDocument candidate(SnapshotLimit + 4096);
      if (store.getBytes("entries", raw.get(), size) == size &&
          !deserializeJson(candidate, raw.get(), size) && validSnapshot(candidate) &&
          (activeSlot < 0 || (candidate["revision"] | 0U) > (memory["revision"] | 0U))) {
        memory = std::move(candidate);
        store.end();
        if (sdAvailable) saveSnapshot();
        else status = "SD no disponible. Copia en flash.";
        return;
      }
    }
    store.end();
  }
  if (!sdAvailable) status = "SD no disponible";
}

void remember(JsonObjectConst event, bool isReminder) {
  loadSnapshot();
  const char* key = isReminder ? "reminders" : "orders";
  const char* otherKey = isReminder ? "orders" : "reminders";
  const String id = event["id"].as<String>();
  DynamicJsonDocument updated(SnapshotLimit + 4096);
  updated["revision"] = memory["revision"] | 0U;
  auto rows = updated.createNestedArray(key);
  for (JsonObjectConst row : memory[key].as<JsonArrayConst>()) {
    if (row["id"].as<String>() != id) {
      rows.add(row);
    }
  }
  while (rows.size() >= MaxEntries) {
    rows.remove(0);
  }
  rows.add(event);
  updated[otherKey].set(memory[otherKey].as<JsonArrayConst>());
  if (updated.overflowed()) {
    status = "Memoria llena";
    return;
  }
  memory = std::move(updated);
  status = "";
  saveSnapshot();
}

void writeLabel(int x, int y, const String& value, uint16_t color, int maxChars) {
  gfx->setFont(nullptr);
  gfx->setTextSize(2);
  gfx->setTextColor(color);
  gfx->setCursor(x, y);
  gfx->print(sanitizeDisplayText(value, false).substring(0, maxChars));
}

void button(int x, int y, int width, const String& label, uint16_t color) {
  gfx->fillRoundRect(x, y, width, 32, 8, uiColorPanel());
  writeLabel(x + 6, y + 8, label, color, (width - 12) / 12);
}

int reminderDate(JsonObjectConst row) {
  const String stamp = row["scheduled_at"] | "";
  if (stamp.length() < 10 || stamp[4] != '-' || stamp[7] != '-') return 0;
  return stamp.substring(0, 4).toInt() * 10000 + stamp.substring(5, 7).toInt() * 100 +
         stamp.substring(8, 10).toInt();
}

int visibleDay() {
  return calendarYear * 10000 + calendarMonth * 100 + calendarDay;
}

int daysInMonth() {
  static const int days[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  const bool leap = calendarYear % 4 == 0 && (calendarYear % 100 != 0 || calendarYear % 400 == 0);
  return days[calendarMonth - 1] + (calendarMonth == 2 && leap ? 1 : 0);
}

int firstWeekday() {
  static const int offsets[] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
  const int year = calendarYear - (calendarMonth < 3 ? 1 : 0);
  return (year + year / 4 - year / 100 + year / 400 + offsets[calendarMonth - 1]) % 7;
}

int calendarCellWidth() {
  return (gfx->width() - 2 * CalendarMargin) / 7;
}

int reminderCount(int date) {
  int count = 0;
  for (JsonObjectConst row : memory["reminders"].as<JsonArrayConst>()) {
    if (reminderDate(row) == date) ++count;
  }
  return count;
}

int storageIndex() {
  if (!reminders) return selected;
  int visibleIndex = 0;
  int storage = 0;
  for (JsonObjectConst row : memory["reminders"].as<JsonArrayConst>()) {
    if (reminderDate(row) == visibleDay() && visibleIndex++ == selected) return storage;
    ++storage;
  }
  return -1;
}

void setInitialCalendarDate() {
  const time_t now = time(nullptr);
  int today = 0;
  if (now >= 1700000000) {
    struct tm local;
    localtime_r(&now, &local);
    today = (local.tm_year + 1900) * 10000 + (local.tm_mon + 1) * 100 + local.tm_mday;
  }
  int newest = 0;
  int upcoming = 0;
  for (JsonObjectConst row : memory["reminders"].as<JsonArrayConst>()) {
    const int date = reminderDate(row);
    if (date > newest) newest = date;
    if (date >= today && date != 0 && (upcoming == 0 || date < upcoming)) upcoming = date;
  }
  const int date = upcoming && today ? upcoming : (newest ? newest : today);
  calendarYear = date / 10000;
  calendarMonth = (date / 100) % 100;
  calendarDay = date % 100;
}

void shiftMonth(int delta) {
  const int month = calendarYear * 12 + calendarMonth - 1 + delta;
  if (month < 12 || month >= 120000) return;
  calendarYear = month / 12;
  calendarMonth = month % 12 + 1;
  calendarDay = 1;
  selected = 0;
  confirming = false;
}

void drawCalendar() {
  const int width = gfx->width();
  const int height = gfx->height();
  if (calendarMonth < 1 || calendarMonth > 12) {
    writeLabel(18, 117, "Sin fecha ni avisos guardados", uiColorMutedText(), 31);
    return;
  }

  char monthLabel[11];
  snprintf(monthLabel, sizeof(monthLabel), "%02d / %04d", calendarMonth, calendarYear);
  button(16, 57, 52, "<", RGB565_WHITE);
  button(width - 68, 57, 52, ">", RGB565_WHITE);
  writeLabel(width / 2 - 53, 66, monthLabel, uiColorAccentBlue(), 10);
  const char* weekdays[] = {"L", "M", "X", "J", "V", "S", "D"};
  const int cellWidth = calendarCellWidth();
  for (int i = 0; i < 7; ++i) {
    writeLabel(CalendarMargin + i * cellWidth + 17, CalendarTop - 24, weekdays[i], uiColorMutedText(), 1);
  }
  const int first = firstWeekday();
  for (int day = 1; day <= daysInMonth(); ++day) {
    const int index = first + day - 1;
    const int x = CalendarMargin + (index % 7) * cellWidth;
    const int y = CalendarTop + (index / 7) * CalendarCellHeight;
    const bool hasReminder = reminderCount(calendarYear * 10000 + calendarMonth * 100 + day) > 0;
    const uint16_t accent = hasReminder ? uiColorAccentPink() : RGB565_WHITE;
    if (day == calendarDay) gfx->fillRoundRect(x + 1, y, cellWidth - 4, CalendarCellHeight - 2, 6, uiColorPanel());
    writeLabel(x + (day < 10 ? 18 : 12), y + 5, String(day), accent, 2);
    if (hasReminder) gfx->fillCircle(x + cellWidth / 2, y + 24, 2, accent);
  }

  const int count = reminderCount(visibleDay());
  if (count == 0) {
    writeLabel(18, 342, "Sin avisos para este dia", uiColorMutedText(), 30);
    return;
  }
  if (selected >= count) selected = count - 1;
  const int index = storageIndex();
  if (index < 0) return;
  JsonObjectConst row = memory["reminders"].as<JsonArrayConst>()[index];
  String when = row["scheduled_at"] | "";
  String text = row["text"] | "";
  if (text.isEmpty()) text = "Alarma sin texto";
  const int chars = (width - 36) / 12;
  writeLabel(18, 339, when.substring(11, 16) + "  Aviso " + String(row["id"] | ""), uiColorAccentBlue(), chars);
  writeLabel(18, 364, text, RGB565_WHITE, chars);
  if (static_cast<int>(text.length()) > chars) {
    writeLabel(18, 387, text.substring(chars), RGB565_WHITE, chars);
  }
  button(10, height - 81, width - 20, confirming ? "Confirmar ocultar" : "Ocultar del reloj", uiColorAccentPink());
  if (count > 1) {
    button(8, height - 43, 51, "<", RGB565_WHITE);
    button(width - 59, height - 43, 51, ">", RGB565_WHITE);
    writeLabel(width / 2 - 17, height - 35, String(selected + 1) + "/" + String(count), RGB565_WHITE, 6);
  }
}

constexpr int MaxFeeds = 40;
constexpr int ChartButtonY = 391;
struct FeedTotal { String code; double kg = 0; };
struct FeedTotals {
  FeedTotal entries[MaxFeeds];
  int count = 0;
  int skipped = 0;

  bool add(const String& code, double kg) {
    if (code.isEmpty() || code.length() > 24 || !isfinite(kg) || kg < 0) return false;
    for (int i = 0; i < count; ++i) {
      if (entries[i].code == code) { entries[i].kg += kg; return true; }
    }
    if (count == MaxFeeds) return false;
    entries[count++] = {code, kg};
    return true;
  }
};
constexpr const char* DefaultFeeds[] = {"CM-20", "CC-21", "CC-31", "CC-32"};
constexpr uint32_t DefaultPrices[] = {245, 275, 260, 295};  // Thousandths of EUR/kg.
bool pricesOpen = false;
int graphView = 0;
int graphPage = 0;
int priceIndex = 0;
int editedPrice = 0;
FeedTotals priceFeeds;

bool readFeedTotals(JsonObjectConst order, FeedTotals& result) {
  double total = 0;
  JsonObjectConst breakdown = order["kg"].as<JsonObjectConst>();
  if (breakdown.size()) {
    for (JsonPairConst piece : breakdown) {
      if (!piece.value().is<double>()) return false;
      const double weight = piece.value().as<double>();
      if (weight <= 0 || !result.add(piece.key().c_str(), weight)) return false;
      total += weight;
    }
  } else {
    // Older confirmed orders stored the same details in display text.
    const String lines = order["lines"] | "";
    size_t from = 0;
    while (from < lines.length()) {
      int end = lines.indexOf(", ", from);
      if (end < 0) end = lines.length();
      const String line = lines.substring(from, end);
      String code;
      String quantity;
      const int colon = line.indexOf(": ");
      const int kilos = line.indexOf(" kg");
      if (kilos < 1) return false;
      if (colon >= 0 && colon < kilos) {
        code = line.substring(0, colon);
        quantity = line.substring(colon + 2, kilos);
      } else {
        const int start = line.indexOf(" kg de ");
        if (start < 1) return false;
        const int stop = line.indexOf(" al silo ", start + 7);
        if (stop < 0) return false;
        code = line.substring(start + 7, stop);
        quantity = line.substring(0, start);
      }
      char* tail = nullptr;
      const double weight = strtod(quantity.c_str(), &tail);
      if (!tail || *tail || tail == quantity.c_str() || weight <= 0 || !result.add(code, weight)) return false;
      total += weight;
      from = end + 2;
    }
  }
  const double expected = order["kilos"].as<double>();
  return expected > 0 && result.count > 0 && fabs(total - expected) <= fmax(0.01, expected * 0.00001);
}

FeedTotals savedFeedTotals() {
  FeedTotals totals;
  for (JsonObjectConst row : memory["orders"].as<JsonArrayConst>()) {
    FeedTotals order;
    if (!readFeedTotals(row, order)) { ++totals.skipped; continue; }
    int additional = 0;
    for (int i = 0; i < order.count; ++i) {
      bool known = false;
      for (int j = 0; j < totals.count; ++j) known |= totals.entries[j].code == order.entries[i].code;
      if (!known) ++additional;
    }
    if (totals.count + additional > MaxFeeds) { ++totals.skipped; continue; }
    for (int i = 0; i < order.count; ++i) totals.add(order.entries[i].code, order.entries[i].kg);
  }
  return totals;
}

String priceKey(const String& code) {
  uint32_t hash = 2166136261U;
  for (size_t i = 0; i < code.length(); ++i) hash = (hash ^ uint8_t(code[i])) * 16777619U;
  char key[12];
  snprintf(key, sizeof(key), "p%08lx", static_cast<unsigned long>(hash));
  return String(key);
}

uint32_t priceFor(const String& code, Preferences& prices) {
  for (size_t i = 0; i < sizeof(DefaultPrices) / sizeof(DefaultPrices[0]); ++i) {
    if (code == DefaultFeeds[i]) return prices.getUInt(priceKey(code).c_str(), DefaultPrices[i]);
  }
  const uint32_t fallback = 310 + strtoul(priceKey(code).c_str() + 1, nullptr, 16) % 87;
  return prices.getUInt(priceKey(code).c_str(), fallback);
}

void selectPrice(int index) {
  priceIndex = constrain(index, 0, priceFeeds.count - 1);
  Preferences prices;
  prices.begin("feed-prices", true);
  editedPrice = priceFor(priceFeeds.entries[priceIndex].code, prices);
  prices.end();
}

void drawPrices() {
  const int width = gfx->width();
  const String code = priceFeeds.entries[priceIndex].code;
  writeLabel(26, 105, "Pienso " + code, uiColorAccentPink(), 28);
  button(14, 155, 64, "<", RGB565_WHITE);
  button(width - 78, 155, 64, ">", RGB565_WHITE);
  writeLabel(153, 163, String(priceIndex + 1) + "/" + String(priceFeeds.count), RGB565_WHITE, 9);
  writeLabel(43, 230, String(editedPrice / 1000.0, 3) + " EUR/kg", RGB565_WHITE, 30);
  constexpr const char* labels[] = {"-0.010", "-0.001", "+0.001", "+0.010"};
  for (int i = 0; i < 4; ++i) button(10 + i * 98, 294, 91, labels[i], uiColorAccentBlue());
  button(10, 370, width - 20, "Guardar precio", uiColorAccentPink());
}

uint16_t graphColor(int index) {
  const uint8_t colors[][3] = {{168, 96, 255}, {79, 225, 152}, {83, 174, 246},
                               {241, 122, 170}, {248, 190, 85}, {177, 180, 205}};
  const auto& rgb = colors[index % 6];
  return gfx->color565(rgb[0], rgb[1], rgb[2]);
}

void drawCostBars(const FeedTotals& totals) {
  constexpr int left = 34, right = 376, top = 154, bottom = 313, barWidth = 46;
  Preferences prices;
  prices.begin("feed-prices", true);
  double costs[MaxFeeds];
  double scale = 0;
  for (int i = 0; i < totals.count; ++i) {
    costs[i] = totals.entries[i].kg * priceFor(totals.entries[i].code, prices) / 1000.0;
    scale = fmax(scale, costs[i]);
  }
  prices.end();
  const int lastPage = (totals.count - 1) / 4;
  graphPage = constrain(graphPage, 0, lastPage);
  const int start = graphPage * 4;
  const int columns = min(4, totals.count - start);
  const int spacing = (right - left) / columns;
  gfx->fillRect(left, bottom, right - left, 2, uiColorMutedText());
  for (int i = 0; i < columns; ++i) {
    const int index = start + i;
    const int center = left + spacing * i + spacing / 2;
    const int bar = scale > 0 ? int(costs[index] * (bottom - top) / scale) : 0;
    if (bar) gfx->fillRect(center - barWidth / 2, bottom - bar, barWidth, bar, graphColor(i % 2));
    const String cost = String(costs[index], 0);
    writeLabel(center - int(cost.length()) * 6, bottom - bar - 23, cost, RGB565_WHITE, 9);
    writeLabel(center - 36, bottom + 12, totals.entries[index].code, uiColorMutedText(), 6);
  }
  if (lastPage) {
    button(18, 345, 56, "<", RGB565_WHITE);
    button(334, 345, 56, ">", RGB565_WHITE);
    writeLabel(174, 353, String(graphPage + 1) + "/" + String(lastPage + 1), RGB565_WHITE, 6);
  }
}

void drawKilosPie(const FeedTotals& totals) {
  double total = 0;
  for (int i = 0; i < totals.count; ++i) total += totals.entries[i].kg;
  constexpr int cx = 112, cy = 235, radius = 78;
  if (totals.count == 1) {
    const uint16_t color = graphColor(0);
    gfx->fillCircle(cx, cy, radius, color);
    gfx->fillRect(213, 214, 12, 12, color);
    writeLabel(232, 212, totals.entries[0].code, RGB565_WHITE, 14);
    writeLabel(232, 242, "100%", RGB565_WHITE, 14);
    return;
  }
  const int slices = min(totals.count, 6);
  double used = 0;
  for (int i = 0; i < slices; ++i) {
    const bool other = i == 5 && totals.count > 6;
    const double weight = other ? total - used : totals.entries[i].kg;
    const float start = used * 2 * PI / total - PI / 2;
    used += weight;
    const float stop = used * 2 * PI / total - PI / 2;
    const int steps = max(1, int(ceilf((stop - start) / 0.06f)));
    for (int step = 0; step < steps; ++step) {
      const float a = start + (stop - start) * step / steps;
      const float b = start + (stop - start) * (step + 1) / steps;
      gfx->fillTriangle(cx, cy, cx + lroundf(radius * cosf(a)), cy + lroundf(radius * sinf(a)),
                         cx + lroundf(radius * cosf(b)), cy + lroundf(radius * sinf(b)), graphColor(i));
    }
    const int y = 155 + i * 29;
    gfx->fillRect(213, y + 2, 12, 12, graphColor(i));
    writeLabel(232, y, (other ? String("Otros") : totals.entries[i].code) +
                      " " + String(100 * weight / total, 1) + "%", RGB565_WHITE, 14);
  }
}

void drawOrderCharts() {
  if (graphView == 1) {
    button(14, 125, gfx->width() - 28, "Grafico de kilos", uiColorAccentPink());
    button(14, 185, gfx->width() - 28, "Grafico de costes", uiColorAccentBlue());
    writeLabel(22, 260, "Puedes abrirlos por voz", uiColorMutedText(), 30);
  } else {
    const FeedTotals totals = savedFeedTotals();
    gfx->fillRoundRect(18, 72, gfx->width() - 36, 310, 12, uiColorPanel());
    writeLabel(34, 90, graphView == 2 ? "Reparto por kilos (%)" : "Coste estimado (EUR)", RGB565_WHITE, 28);
    writeLabel(34, 116, "Pedidos guardados", uiColorMutedText(), 28);
    if (!totals.count) writeLabel(34, 193, "Sin desglose por pienso", uiColorMutedText(), 28);
    else if (graphView == 2) drawKilosPie(totals);
    else drawCostBars(totals);
    if (totals.skipped) writeLabel(20, 432, String(totals.skipped) + " pedidos sin desglose", uiColorMutedText(), 30);
  }
  button(10, ChartButtonY, gfx->width() - 20, "Volver", RGB565_WHITE);
}

void drawOrders() {
  if (graphView) { drawOrderCharts(); return; }
  button(10, ChartButtonY, gfx->width() - 20, "Graficos", uiColorAccentPink());
  const int width = gfx->width();
  const int height = gfx->height();
  const int chars = (width - 36) / 12;
  JsonArrayConst rows = memory["orders"].as<JsonArrayConst>();
  if (rows.size() == 0) {
    writeLabel(18, 116, "Sin pedidos", uiColorMutedText(), chars);
    return;
  }
  if (selected >= static_cast<int>(rows.size())) selected = rows.size() - 1;
  JsonObjectConst row = rows[selected];
  gfx->fillRoundRect(10, 96, width - 20, ChartButtonY - 108, 10, uiColorPanel());
  writeLabel(18, 113, "Pedido " + String(row["id"] | ""), uiColorAccentBlue(), chars);
  writeLabel(18, 146, "Granja " + String(row["farm"] | "") + " / Lote " + String(row["lot"] | ""), RGB565_WHITE, chars);
  String date = row["date"] | "";
  if (date.length() == 8) {
    date = date.substring(6) + "/" + date.substring(4, 6) + "/" + date.substring(0, 4);
  }
  writeLabel(18, 180, String(row["kilos"].as<float>(), 1) + " kg / " + date, RGB565_WHITE, chars);
  const String lines = row["lines"] | "";
  for (int i = 0; i < 4 && i * chars < static_cast<int>(lines.length()); ++i) {
    writeLabel(18, 222 + 24 * i, lines.substring(i * chars), uiColorMutedText(), chars);
  }
  button(8, height - 54, 51, "<", RGB565_WHITE);
  button(width - 59, height - 54, 51, ">", RGB565_WHITE);
  writeLabel(width / 2 - 26, height - 46, String(selected + 1) + "/" + String(rows.size()), RGB565_WHITE, 6);
}

void hideSelectedReminder() {
  const int index = storageIndex();
  if (index < 0) return;
  if (!confirming) {
    confirming = true;
    return;
  }
  confirming = false;
  memory["reminders"].as<JsonArray>().remove(index);
  status = "Oculto en el reloj";
  saveSnapshot();
}
}  // namespace

bool watchMemoryOpen() {
  return opened;
}

void consumeWatchMemoryReply(String& reply) {
  const int marker = reply.indexOf(ReplyMarker);
  if (marker < 0) return;

  const String packet = reply.substring(marker + sizeof(ReplyMarker) - 1);
  reply.remove(marker);
  if (!packet.endsWith("]]") || packet.length() > 401) return;

  DynamicJsonDocument document(1536);
  if (deserializeJson(document, packet.c_str(), packet.length() - 2)) return;
  JsonObjectConst event = document.as<JsonObjectConst>();
  const String id = event["id"] | "";
  const String kind = event["kind"] | "";
  if (kind == "order_batch" &&
      (reply.startsWith("Pedidos creados:") || reply.startsWith("Pedidos confirmados:"))) {
    for (JsonArrayConst part : event["orders"].as<JsonArrayConst>()) {
      const String partId = part[0] | "";
      if (partId.isEmpty() || partId.length() > 64 || !part[1].is<float>()) continue;
      DynamicJsonDocument entry(512);
      entry["id"] = partId;
      entry["farm"] = event["farm"].as<String>();
      entry["date"] = event["date"].as<String>();
      entry["lot"] = event["lot"].as<String>();
      entry["kilos"] = part[1].as<float>();
      if (part[2].is<JsonObjectConst>()) entry["kg"].set(part[2]);
      remember(entry.as<JsonObjectConst>(), false);
    }
    return;
  }
  if (id.length() == 0 || id.length() > 64) return;
  if (kind == "reminder" && reply == "Recordatorio creado." &&
      event["scheduled_at"].is<const char*>()) {
    remember(event, true);
  } else if (kind == "reminder_cancel" && reply == "Aviso " + id + " cancelado.") {
    loadSnapshot();
    auto rows = memory["reminders"].as<JsonArray>();
    for (size_t index = 0; index < rows.size(); ++index) {
      if (rows[index]["id"].as<String>() == id) {
        rows.remove(index);
        saveSnapshot();
        break;
      }
    }
  } else if (kind == "order" && reply == "Pedido " + id + " creado." &&
             event["date"].is<const char*>() &&
             event["farm"].is<const char*>() && event["kilos"].is<float>()) {
    remember(event, false);
  }
}

void renderWatchMemory() {
  if (screenLocked) return;
  const int width = gfx->width();
  const int height = gfx->height();
  gfx->fillScreen(uiColorBackground());
  gfx->fillRect(0, 0, width, 48, uiColorHeader());
  writeLabel(18, 16, pricesOpen ? "Precios por kilo" : reminders ? "Calendario" : graphView ? "Graficos" : "Pedidos", uiColorAccentBlue(), 19);
  drawHomeBackButton();
  if (pricesOpen) drawPrices();
  else if (reminders) drawCalendar();
  else drawOrders();
  const int statusY = reminders ? CalendarTop + 6 * CalendarCellHeight : height - 18;
  writeLabel(14, statusY, status, uiColorMutedText(), (width - 28) / 12);
}

void openWatchMemory(bool showReminders) {
  opened = true;
  touched = false;
  reminders = showReminders;
  pricesOpen = false;
  graphView = 0;
  confirming = false;
  loadSnapshot();
  if (reminders) {
    setInitialCalendarDate();
    selected = 0;
  } else {
    const int count = memory["orders"].as<JsonArrayConst>().size();
    selected = count > 0 ? count - 1 : 0;
  }
  renderWatchMemory();
}

void openOrderChart(bool showCost) {
  uiMode = UI_MODE_HOME;
  openWatchMemory(false);
  graphView = showCost ? 3 : 2;
  graphPage = 0;
  renderWatchMemory();
}

void openFeedPrices() {
  uiMode = UI_MODE_HOME;
  openWatchMemory(false);
  pricesOpen = true;
  status = "";
  priceFeeds = savedFeedTotals();
  for (const char* code : DefaultFeeds) priceFeeds.add(code, 0);
  selectPrice(0);
  renderWatchMemory();
}

void closeWatchMemory() {
  opened = false;
  confirming = false;
}

void serviceWatchMemory() {
  TouchPoint point;
  if (!readTouchPoint(point)) return;
  if (!point.touched) {
    touched = false;
    return;
  }
  if (touched) return;
  touched = true;
  markUserInteraction();
  if (isHomeBackTap(point.x, point.y)) {
    if (pricesOpen) openLocalVoiceMenu(LocalVoiceMenu::Settings);
    else showHomeMenu();
    return;
  }

  const int height = gfx->height();
  const int width = gfx->width();
  const int x = point.x;
  const int y = point.y;
  if (pricesOpen) {
    if (y >= 155 && y < 187) {
      if (x < 78) selectPrice(priceIndex - 1);
      else if (x >= width - 78) selectPrice(priceIndex + 1);
      status = "";
    } else if (y >= 294 && y < 326 && x >= 10 && x < 402) {
      constexpr int delta[] = {-10, -1, 1, 10};
      editedPrice = constrain(editedPrice + delta[(x - 10) / 98], 0, 100000);
      status = "";
    } else if (y >= 370 && y < 402) {
      Preferences prices;
      status = "No se pudo guardar";
      if (prices.begin("feed-prices", false)) {
        if (prices.putUInt(priceKey(priceFeeds.entries[priceIndex].code).c_str(), editedPrice)) status = "Precio guardado";
        prices.end();
      }
    }
  } else if (!reminders && y >= ChartButtonY && y < ChartButtonY + 32) {
    graphView = graphView > 1 ? 1 : graphView == 1 ? 0 : 1;
    graphPage = 0;
  } else if (graphView) {
    if (graphView == 1 && y >= 125 && y < 157) graphView = 2;
    else if (graphView == 1 && y >= 185 && y < 217) graphView = 3;
    else if (graphView == 3 && y >= 345 && y < 377) {
      if (x < 75) --graphPage;
      if (x > width - 77) ++graphPage;
    }
  } else if (reminders) {
    if (calendarMonth < 1 || calendarMonth > 12) return;
    if (y >= 57 && y < 89) {
      if (x < 70) shiftMonth(-1);
      else if (x > width - 70) shiftMonth(1);
    } else if (y >= CalendarTop && y < CalendarTop + 6 * CalendarCellHeight &&
               x >= CalendarMargin && x < CalendarMargin + 7 * calendarCellWidth()) {
      const int column = (x - CalendarMargin) / calendarCellWidth();
      const int day = (y - CalendarTop) / CalendarCellHeight * 7 +
                      column - firstWeekday() + 1;
      if (day >= 1 && day <= daysInMonth()) {
        calendarDay = day;
        selected = 0;
        confirming = false;
      }
    } else if (y >= height - 81 && y < height - 49) {
      hideSelectedReminder();
    } else if (y >= height - 43 && y < height - 11) {
      const int count = reminderCount(visibleDay());
      if (x < 60 && selected > 0) --selected;
      if (x > width - 60 && selected + 1 < count) ++selected;
      confirming = false;
    }
  } else if (y >= height - 54 && y < height - 22) {
    const int count = memory["orders"].as<JsonArrayConst>().size();
    if (x < 60 && selected > 0) --selected;
    if (x > width - 60 && selected + 1 < count) ++selected;
  }
  renderWatchMemory();
}
