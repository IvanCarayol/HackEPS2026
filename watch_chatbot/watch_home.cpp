#include "watch_app.h"

namespace {
constexpr const char* menuLabels[] = {"Chat", "Calendario", "Pedidos", "Wi-Fi"};
constexpr int menuCount = sizeof(menuLabels) / sizeof(menuLabels[0]);
constexpr int firstRowY = 132;
constexpr int rowStep = 84;
constexpr int rowHeight = 68;
constexpr int tapTravel = 24;
bool touchHeld = false;
int startX, startY, lastX, lastY, maxTravel;

void drawHomeActions() {
  setUiFont(gfx, 4);
  for (int i = 0; i < menuCount; ++i) {
    const int y = firstRowY + i * rowStep;
    const int width = gfx->width() - 2 * UI_TEXT_INSET;
    const bool primary = i == 0;
    const bool calendar = i == 1;
    const uint16_t fill = primary ? uiColorAccent() :
                          calendar ? uiColorSecondarySurface() : uiColorPanel();
    const uint16_t ink = primary ? uiColorBackground() : uiColorPrimaryText();
    gfx->fillRect(UI_TEXT_INSET, y, width, rowHeight, fill);
    gfx->setTextColor(ink);
    gfx->setCursor(UI_TEXT_INSET + 20, y + 18);
    gfx->print(menuLabels[i]);
    gfx->setTextColor(calendar ? uiColorSecondaryAccent() : ink);
    gfx->setCursor(gfx->width() - UI_TEXT_INSET - 36, y + 18);
    gfx->print(">");
  }
}
}  // namespace

void drawHomeClock() {
  gfx->fillRect(0, 48, gfx->width(), 62, uiColorBackground());
  drawCenteredLine(currentSpainTimeText(), 58, uiColorPrimaryText(), 5);
}

void renderHomeScreen() {
  if (screenLocked) return;
  gfx->fillScreen(uiColorBackground());
  gfx->fillRect(0, 0, gfx->width(), 48, uiColorHeader());
  useUiTextStyle(uiColorPrimaryText());
  gfx->setCursor(UI_TEXT_INSET, 20);
  printUiText("VallChat");
  drawBatteryIndicator();
  drawHomeClock();
  drawHomeActions();
}

void drawHomeBackButton() {
  const int x = gfx->width() - UI_TEXT_INSET - 102;
  gfx->fillRoundRect(x, 4, 102, 40, 12, uiColorPanel());
  useUiTextStyle(uiColorPrimaryText());
  gfx->setCursor(x + 13, 20);
  printUiText("< Menú");
}

bool isHomeBackTap(int x, int y) {
  return x >= gfx->width() - UI_TEXT_INSET - 110 && x < gfx->width() - UI_TEXT_INSET + 8 && y >= 0 && y < 48;
}

void showHomeMenu() {
  closeWatchMemory();
  uiMode = UI_MODE_HOME;
  touchHeld = false;
  touchDown = false;
  wifiUiTouchDown = false;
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
    if (!touchHeld) {
      markUserInteraction();
      touchHeld = true;
      startX = point.x;
      startY = point.y;
      maxTravel = 0;
    }
    lastX = point.x;
    lastY = point.y;
    maxTravel = max(maxTravel, max(abs(lastX - startX), abs(lastY - startY)));
    return;
  }
  if (!touchHeld) return;
  touchHeld = false;

  if (maxTravel > tapTravel) return;
  const int x = (startX + lastX) / 2;
  const int y = (startY + lastY) / 2;
  if (x < UI_TEXT_INSET - 8 || x >= gfx->width() - UI_TEXT_INSET + 8 ||
      y < firstRowY - 6 || y >= firstRowY + (menuCount - 1) * rowStep + rowHeight + 6) return;
  const int rowPosition = y - firstRowY + 6;
  if (rowPosition % rowStep >= rowHeight + 12) return;
  switch (rowPosition / rowStep) {
    case 0:
      uiMode = UI_MODE_CHAT;
      showIdlePrompt();
      break;
    case 1: openWatchMemory(true); break;
    case 2: openWatchMemory(false); break;
    case 3: startWiFiSelection(); break;
  }
}
