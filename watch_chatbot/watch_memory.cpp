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
bool touched = false;
int touchStartX = 0;
int touchStartY = 0;
int touchLastX = 0;
int touchLastY = 0;
bool touchMoved = false;
bool reminders = true;
bool confirming = false;
int selected = 0;
int calendarYear = 0;
int calendarMonth = 0;
int calendarDay = 0;
constexpr int CalendarTop = 118;
constexpr int CalendarCellHeight = 35;
constexpr int CalendarMargin = UI_TEXT_INSET;
constexpr int MemoryButtonHeight = 42;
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
  useUiTextStyle(color);
  const String label = sanitizeDisplayText(value, false);
  x = max(x, UI_TEXT_INSET);
  const int visibleChars = min(maxChars, (gfx->width() - UI_TEXT_INSET - x) / 12);
  if (visibleChars <= 0) return;
  gfx->setCursor(x, min(y, gfx->height() - UI_TEXT_INSET - 16));
  printUiText(label.substring(0, utf8SafePrefixLength(label, visibleChars)));
}

void button(int x, int y, int width, const String& label, uint16_t color) {
  gfx->fillRoundRect(x, y, width, MemoryButtonHeight, 8, uiColorPanel());
  writeLabel(x + 10, y + 13, label, color, (width - 20) / 12);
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
  button(16, 52, 68, "<", RGB565_WHITE);
  button(width - 84, 52, 68, ">", RGB565_WHITE);
  writeLabel(width / 2 - 53, 66, monthLabel, uiColorPrimaryText(), 10);
  const char* weekdays[] = {"L", "M", "X", "J", "V", "S", "D"};
  const int cellWidth = calendarCellWidth();
  for (int i = 0; i < 7; ++i) {
    writeLabel(CalendarMargin + i * cellWidth + (cellWidth - 12) / 2, CalendarTop - 20, weekdays[i], uiColorMutedText(), 1);
  }
  const int first = firstWeekday();
  for (int day = 1; day <= daysInMonth(); ++day) {
    const int index = first + day - 1;
    const int x = CalendarMargin + (index % 7) * cellWidth;
    const int y = CalendarTop + (index / 7) * CalendarCellHeight;
    const bool hasReminder = reminderCount(calendarYear * 10000 + calendarMonth * 100 + day) > 0;
    if (day == calendarDay) {
      const uint16_t fill = hasReminder ? uiColorSecondarySurface() : uiColorPanel();
      gfx->fillRoundRect(x + 1, y, cellWidth - 4, CalendarCellHeight - 2, 6, fill);
      gfx->drawRoundRect(x + 1, y, cellWidth - 4, CalendarCellHeight - 2, 6,
                         hasReminder ? uiColorSecondaryAccent() : uiColorMutedText());
    }
    writeLabel(x + (cellWidth - (day < 10 ? 12 : 24)) / 2, y + 5, String(day), uiColorPrimaryText(), 2);
    if (hasReminder) gfx->fillCircle(x + cellWidth / 2, y + 24, 2, uiColorSecondaryAccent());
  }

  const int count = reminderCount(visibleDay());
  if (count == 0) {
    writeLabel(18, 347, "Sin avisos para este día", uiColorMutedText(), 30);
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
  writeLabel(18, 346, when.substring(11, 16) + "  Aviso " + String(row["id"] | ""), uiColorSecondaryAccent(), chars);
  String wrapped[2];
  const int lineCount = splitTextIntoLines(sanitizeDisplayText(text, true), wrapped, 2, chars);
  for (int i = 0; i < lineCount; ++i) {
    writeLabel(18, 369 + 21 * i, wrapped[i], RGB565_WHITE, chars);
  }
  button(10, height - 92, width - 20, confirming ? "Confirmar ocultar" : "Ocultar del reloj", uiColorPrimaryText());
  if (count > 1) {
    button(8, height - 46, 74, "<", RGB565_WHITE);
    button(width - 82, height - 46, 74, ">", RGB565_WHITE);
    writeLabel(width / 2 - 17, height - 35, String(selected + 1) + "/" + String(count), RGB565_WHITE, 6);
  }
}

void drawOrders() {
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
  gfx->fillRoundRect(10, 96, width - 20, height - 195, 10, uiColorPanel());
  writeLabel(18, 113, "Pedido " + String(row["id"] | ""), uiColorPrimaryText(), chars);
  writeLabel(18, 146, "Granja " + String(row["farm"] | "") + " / Lote " + String(row["lot"] | ""), RGB565_WHITE, chars);
  String date = row["date"] | "";
  if (date.length() == 8) {
    date = date.substring(6) + "/" + date.substring(4, 6) + "/" + date.substring(0, 4);
  }
  writeLabel(18, 180, String(row["kilos"].as<float>(), 1) + " kg / " + date, RGB565_WHITE, chars);
  const String lines = row["lines"] | "";
  String wrapped[6];
  const int lineCount = splitTextIntoLines(sanitizeDisplayText(lines, true), wrapped, 6, chars);
  for (int i = 0; i < lineCount; ++i) {
    writeLabel(18, 222 + 24 * i, wrapped[i], uiColorMutedText(), chars);
  }
  button(8, height - 56, 74, "<", RGB565_WHITE);
  button(width - 82, height - 56, 74, ">", RGB565_WHITE);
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

void renderWatchMemory() {
  if (screenLocked) return;
  const int width = gfx->width();
  const int height = gfx->height();
  gfx->fillScreen(uiColorBackground());
  gfx->fillRect(0, 0, width, 48, uiColorHeader());
  writeLabel(UI_TEXT_INSET, 20, reminders ? "Calendario" : "Pedidos", uiColorPrimaryText(), 19);
  drawHomeBackButton();
  if (reminders) drawCalendar();
  else drawOrders();
  const int statusY = reminders ? CalendarTop + 6 * CalendarCellHeight : height - 110;
  writeLabel(14, statusY, status, uiColorMutedText(), (width - 28) / 12);
}

void openWatchMemory(bool showReminders) {
  opened = true;
  touched = false;
  reminders = showReminders;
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

void closeWatchMemory() {
  opened = false;
  confirming = false;
}

void serviceWatchMemory() {
  TouchPoint point;
  if (!readTouchPoint(point)) return;
  if (point.touched) {
    if (!touched) {
      touched = true;
      touchMoved = false;
      touchStartX = point.x;
      touchStartY = point.y;
      markUserInteraction();
    }
    touchLastX = point.x;
    touchLastY = point.y;
    touchMoved = touchMoved || abs(touchLastX - touchStartX) > 20 ||
                 abs(touchLastY - touchStartY) > 20;
    return;
  }
  if (!touched) return;
  touched = false;
  if (touchMoved) return;

  const int x = (touchStartX + touchLastX) / 2;
  const int y = (touchStartY + touchLastY) / 2;
  if (isHomeBackTap(x, y)) {
    showHomeMenu();
    return;
  }
  const int height = gfx->height();
  const int width = gfx->width();
  if (reminders) {
    if (calendarMonth < 1 || calendarMonth > 12) return;
    if (y >= 50 && y < 96) {
      if (x < 90) shiftMonth(-1);
      else if (x >= width - 90) shiftMonth(1);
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
    } else if (y >= height - 92 && y < height - 50 && x >= 10 && x < width - 10) {
      hideSelectedReminder();
    } else if (y >= height - 46 && y < height) {
      const int count = reminderCount(visibleDay());
      if (x < 86 && selected > 0) --selected;
      if (x >= width - 86 && selected + 1 < count) ++selected;
      confirming = false;
    }
  } else if (y >= height - 56 && y < height - 10) {
    const int count = memory["orders"].as<JsonArrayConst>().size();
    if (x < 86 && selected > 0) --selected;
    if (x >= width - 86 && selected + 1 < count) ++selected;
  }
  renderWatchMemory();
}
