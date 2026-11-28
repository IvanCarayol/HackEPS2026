#include <memory>
#include <utility>
#include "watch_app.h"

namespace {
constexpr size_t SnapshotLimit = 10000;
constexpr int MaxEntries = 10;
constexpr char ReplyMarker[] = "\n[[MEM1:";
constexpr int ButtonWidth = 96;

DynamicJsonDocument memory(0);
bool loaded = false;
bool opened = false;
bool touched = true;
bool reminders = true;
bool confirming = false;
int selected = 0;
String status;

const char* section() {
  return reminders ? "reminders" : "orders";
}

void saveSnapshot() {
  String encoded;
  serializeJson(memory, encoded);
  Preferences store;
  if (encoded.length() > SnapshotLimit || !store.begin("watch-memory", false)) {
    status = "Error al guardar";
    return;
  }
  if (store.putBytes("entries", encoded.c_str(), encoded.length()) != encoded.length()) {
    status = "Error al guardar";
  }
  store.end();
}

void loadSnapshot() {
  if (loaded) return;
  loaded = true;
  memory = DynamicJsonDocument(SnapshotLimit + 4096);
  Preferences store;
  if (!store.begin("watch-memory", true)) return;
  const size_t size = store.getBytesLength("entries");
  if (size > 0 && size <= SnapshotLimit) {
    std::unique_ptr<char[]> raw(new char[size]);
    if (store.getBytes("entries", raw.get(), size) == size) {
      deserializeJson(memory, raw.get(), size);
    }
  }
  store.end();
}

void remember(JsonObjectConst event, bool isReminder) {
  loadSnapshot();
  const char* key = isReminder ? "reminders" : "orders";
  const char* otherKey = isReminder ? "orders" : "reminders";
  const String id = event["id"].as<String>();
  DynamicJsonDocument updated(SnapshotLimit + 4096);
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

void draw() {
  const int width = gfx->width();
  const int height = gfx->height();
  const int chars = (width - 36) / 12;
  const int half = width / 2;
  gfx->fillScreen(uiColorBackground());
  gfx->fillRect(0, 0, width, 48, uiColorHeader());
  button(8, 8, 72, "Chat", RGB565_WHITE);
  writeLabel(98, 16, "Memoria", uiColorAccentBlue(), chars);
  button(8, 54, half - 12, "Avisos", reminders ? uiColorAccentBlue() : uiColorMutedText());
  button(half + 4, 54, half - 12, "Pedidos", reminders ? uiColorMutedText() : uiColorAccentBlue());
  JsonArrayConst rows = memory[section()].as<JsonArrayConst>();
  if (rows.size() == 0) {
    writeLabel(18, 116, reminders ? "Sin recordatorios" : "Sin pedidos", uiColorMutedText(), chars);
  } else {
    if (selected >= static_cast<int>(rows.size())) selected = rows.size() - 1;
    JsonObjectConst row = rows[selected];
    gfx->fillRoundRect(10, 96, width - 20, height - 195, 10, uiColorPanel());
    if (reminders) {
      String text = row["text"] | "";
      String when = row["scheduled_at"] | "";
      when.replace('T', ' ');
      const String title = String(row["status"] | "") == "dismissed" ? "Aviso cerrado " : "Aviso ";
      writeLabel(18, 108, title + String(row["id"] | ""), uiColorAccentBlue(), chars);
      writeLabel(18, 134, when.substring(0, 16), RGB565_WHITE, chars);
      if (text.isEmpty()) text = "Alarma sin texto";
      for (int i = 0; i < 3 && i * chars < static_cast<int>(text.length()); ++i) {
        writeLabel(18, 160 + 22 * i, text.substring(i * chars), RGB565_WHITE, chars);
      }
      button(10, height - 92, width - 20, confirming ? "Confirmar ocultar" : "Ocultar del reloj", uiColorAccentPink());
    } else {
      writeLabel(18, 108, "Pedido " + String(row["id"] | ""), uiColorAccentBlue(), chars);
      writeLabel(18, 134, "Granja " + String(row["farm"] | "") + " / " + String(row["lot"] | ""), RGB565_WHITE, chars);
      writeLabel(18, 160, String(row["kilos"].as<float>(), 1) + " kg / " + String(row["date"] | ""), RGB565_WHITE, chars);
      const String lines = row["lines"] | "";
      for (int i = 0; i < 3 && i * chars < static_cast<int>(lines.length()); ++i) {
        writeLabel(18, 186 + 22 * i, lines.substring(i * chars), uiColorMutedText(), chars);
      }
    }
    button(8, height - 54, 51, "<", RGB565_WHITE);
    button(width - 59, height - 54, 51, ">", RGB565_WHITE);
    writeLabel(width / 2 - 26, height - 46, String(selected + 1) + "/" + String(rows.size()), RGB565_WHITE, 6);
  }
  writeLabel(10, height - 18, status, uiColorMutedText(), chars);
}

void hideSelectedReminder() {
  JsonArray rows = memory["reminders"].as<JsonArray>();
  if (selected >= static_cast<int>(rows.size())) return;
  if (!confirming) {
    confirming = true;
    return;
  }
  confirming = false;
  rows.remove(selected);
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
  if (id.length() == 0 || id.length() > 64) return;
  if (kind == "reminder" && reply == "Recordatorio creado." &&
      event["scheduled_at"].is<const char*>()) {
    remember(event, true);
  } else if (kind == "order" && reply == "Pedido " + id + " creado." &&
             event["date"].is<const char*>() &&
             event["farm"].is<const char*>() && event["kilos"].is<float>()) {
    remember(event, false);
  }
}

void drawWatchMemoryButton() {
  if (appState == STATE_IDLE && !reminderOverlay.visible) {
    button(gfx->width() - ButtonWidth - 4, 8, ButtonWidth, "Memoria", uiColorAccentBlue());
  }
}

bool tryOpenWatchMemory(int x, int y) {
  if (appState != STATE_IDLE || x < gfx->width() - ButtonWidth - 4 || y < 8 || y > 40)
    return false;
  opened = true;
  touched = true;
  confirming = false;
  loadSnapshot();
  const int count = memory[section()].as<JsonArrayConst>().size();
  selected = count > 0 ? count - 1 : 0;
  draw();
  return true;
}

void closeWatchMemory() {
  opened = false;
  confirming = false;
}

void serviceWatchMemory() {
  TouchPoint point;
  if (readTouchPoint(point)) {
    if (!point.touched) {
      touched = false;
    } else if (!touched) {
      touched = true;
      markUserInteraction();
      const int height = gfx->height();
      const int width = gfx->width();
      const int count = memory[section()].as<JsonArrayConst>().size();
      if (point.y < 48 && point.x < 90) {
        closeWatchMemory();
        showIdlePrompt();
        return;
      }
      if (point.y >= 54 && point.y < 90) {
        reminders = point.x < width / 2;
        const int tabCount = memory[section()].as<JsonArrayConst>().size();
        selected = tabCount > 0 ? tabCount - 1 : 0;
        confirming = false;
      } else if (count && point.y >= height - 54 && point.y < height - 22) {
        if (point.x < 60 && selected > 0) --selected;
        if (point.x > width - 60 && selected + 1 < count) ++selected;
        confirming = false;
      } else if (reminders && count && point.y >= height - 92 && point.y < height - 60) {
        hideSelectedReminder();
      }
      draw();
    }
  }
}
