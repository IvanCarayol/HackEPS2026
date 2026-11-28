#include "watch_app.h"

namespace {
constexpr int TileMargin = 18;
constexpr int TileGap = 12;
constexpr int TileTop = 105;
constexpr int TileHeight = 124;
constexpr const char* TileLabels[] = {"Wi-Fi", "Chat", "Calendario", "Pedidos"};
bool homeTouchDown = false;
int homeTile = -1;

int tileWidth() {
  return (gfx->width() - 2 * TileMargin - TileGap) / 2;
}

void printCentered(const String& label, int x, int y, int width, int size, uint16_t color) {
  gfx->setFont(nullptr);
  gfx->setTextSize(size);
  gfx->setTextColor(color);
  const int textWidth = static_cast<int>(label.length()) * 6 * size;
  gfx->setCursor(x + (width - textWidth) / 2, y);
  gfx->print(label);
}

int tileAt(int x, int y) {
  for (int i = 0; i < 4; ++i) {
    const int left = TileMargin + (i % 2) * (tileWidth() + TileGap);
    const int top = TileTop + (i / 2) * (TileHeight + TileGap);
    if (x >= left && x < left + tileWidth() && y >= top && y < top + TileHeight) return i;
  }
  return -1;
}
}  // namespace

void drawHomeClock() {
  const int y = gfx->height() - 76;
  gfx->fillRect(0, y, gfx->width(), 76, uiColorHeader());
  printCentered(currentSpainTimeText(), 0, y + 20, gfx->width(), 5, uiColorAccentBlue());
}

void renderHomeScreen() {
  if (screenLocked) return;
  gfx->fillScreen(uiColorBackground());
  gfx->fillRect(0, 0, gfx->width(), 48, uiColorHeader());
  drawBatteryIndicator();
  printCentered("Vall Companys", 0, 63, gfx->width(), 3, RGB565_WHITE);
  for (int i = 0; i < 4; ++i) {
    const int x = TileMargin + (i % 2) * (tileWidth() + TileGap);
    const int y = TileTop + (i / 2) * (TileHeight + TileGap);
    const uint16_t accent = i < 2 ? uiColorAccentBlue() : uiColorAccentPink();
    gfx->fillRoundRect(x, y, tileWidth(), TileHeight, 16, uiColorPanel());
    gfx->drawRoundRect(x, y, tileWidth(), TileHeight, 16, accent);
    printCentered(TileLabels[i], x, y + 51, tileWidth(), 3, RGB565_WHITE);
  }
  drawHomeClock();
}

void drawHomeBackButton() {
  const int x = gfx->width() - 102;
  gfx->fillRoundRect(x, 8, 92, 32, 8, uiColorPanel());
  printCentered("Menu", x, 16, 92, 2, uiColorAccentBlue());
}

bool isHomeBackTap(int x, int y) {
  return x >= gfx->width() - 102 && x < gfx->width() - 10 && y >= 8 && y < 40;
}

void showHomeMenu() {
  closeWatchMemory();
  uiMode = UI_MODE_HOME;
  homeTouchDown = false;
  homeTile = -1;
  statusText = "";
  lastRenderedClockMinute = -1;
  renderCurrentUi();
}

void handleHomeTouch() {
  const uint32_t now = millis();
  if (now - lastTouchPollMs < TOUCH_POLL_MS) return;
  lastTouchPollMs = now;
  TouchPoint point;
  if (!readTouchPoint(point)) return;
  if (point.touched) {
    if (!homeTouchDown) {
      markUserInteraction();
      homeTouchDown = true;
      homeTile = tileAt(point.x, point.y);
    } else if (tileAt(point.x, point.y) != homeTile) {
      homeTile = -1;
    }
    return;
  }
  if (!homeTouchDown) return;
  homeTouchDown = false;
  switch (homeTile) {
    case 0:
      startWiFiSelection();
      break;
    case 1:
      uiMode = UI_MODE_CHAT;
      showIdlePrompt();
      break;
    case 2:
      openWatchMemory(true);
      break;
    case 3:
      openWatchMemory(false);
      break;
  }
}
