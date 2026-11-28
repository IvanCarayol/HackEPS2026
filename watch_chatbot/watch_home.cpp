#include "watch_app.h"
#include <cstring>
#include <memory>
#include <new>

namespace {
constexpr const char* menuLabels[] = {"Wi-Fi", "Chat", "Calendario", "Pedidos"};
constexpr int menuCount = sizeof(menuLabels) / sizeof(menuLabels[0]);
constexpr int menuSpacing = 76;
constexpr int rowHeight = 64;
constexpr int wheelRadius = (menuSpacing * 3 + rowHeight) / 2;
constexpr int tapMargin = 8;
constexpr int tapTravel = 24;
constexpr int wheelBandHeight = wheelRadius / 2;
constexpr uint32_t animationMs = 210;
constexpr uint32_t frameMs = 28;
std::unique_ptr<Arduino_Canvas> wheelCanvas;
int menuSelection = 1;
int offset = 0;
int direction = 0;
uint32_t animationStarted = 0;
uint32_t lastFrame = 0;
bool touchHeld = false;
int startX, startY, lastX, lastY, maxTravel;

int wheelCenter() {
  return gfx->height() / 2 + 18;
}

int wrapItem(int item) {
  return (item + menuCount) % menuCount;
}

static void drawWheelRows(Arduino_GFX* target, int centerY, int offset,
                          int top, int height) {
  const int centerX = target->width() / 2;
  target->fillRect(0, top, target->width(), height, uiColorBackground());
  for (int row = -2; row <= 2; ++row) {
    const int position = row * menuSpacing + offset;
    const int distance = abs(position);
    if (distance > (menuSpacing * 3) / 2) {
      continue;
    }
    const int index = wrapItem(menuSelection + row);
    const int inset = 16 + distance * distance / 320;
    const int y = centerY + position - rowHeight / 2;
    if (y + rowHeight <= top || y >= top + height) {
      continue;
    }
    const int width = target->width() - 2 * inset;
    const bool centered = distance < menuSpacing / 2;
    const uint16_t color = centered ? uiColorAccent() : uiColorPanel();
    const uint16_t ink = centered ? uiColorBackground() : uiColorPrimaryText();
    target->fillRoundRect(inset, y, width, rowHeight, 16, color);
    constexpr int textSize = 3;
    setUiFont(target, textSize);
    target->setTextColor(ink);
    const int textWidth = std::strlen(menuLabels[index]) * 6 * textSize;
    target->setCursor(centerX - textWidth / 2, y + (rowHeight - 8 * textSize) / 2);
    target->print(menuLabels[index]);
  }
}

static void drawMenuWheel(int offset) {
  const int centerY = wheelCenter();
  const int top = centerY - wheelRadius;
  if (!wheelCanvas) {
    drawWheelRows(gfx, centerY, offset, top, wheelRadius * 2);
    return;
  }

  // Reuse a small buffer so each band reaches the display already composed.
  for (int y = top; y < centerY + wheelRadius; y += wheelBandHeight) {
    drawWheelRows(wheelCanvas.get(), centerY - y, offset, 0, wheelBandHeight);
    gfx->draw16bitRGBBitmap(0, y, wheelCanvas->getFramebuffer(), gfx->width(), wheelBandHeight);
  }
}

void animateWheel(uint32_t now) {
  if (direction == 0 || now - lastFrame < frameMs) return;
  lastFrame = now;
  const uint32_t elapsed = now - animationStarted;
  constexpr int scale = 256;
  const int t = min(elapsed, animationMs) * scale / animationMs;
  const int eased = t * t * (3 * scale - 2 * t) / (scale * scale);
  const int next = direction * (menuSpacing * (scale - eased) + scale / 2) / scale;
  if (offset != next) {
    offset = next;
    drawMenuWheel(offset);
  }
  if (elapsed >= animationMs) {
    direction = 0;
    wheelCanvas.reset();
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
  drawMenuWheel(offset);
  drawCenteredLine("Toca una opción", 426, RGB565_WHITE, 3);
  drawCenteredLine("Desliza para girar", 462, uiColorMutedText(), 2);
}

void drawHomeBackButton() {
  const int x = gfx->width() - 112;
  gfx->fillRoundRect(x, 4, 102, 40, 12, uiColorPanel());
  useUiTextStyle(uiColorAccent());
  gfx->setCursor(x + 13, 20);
  printUiText("< Menú");
}

bool isHomeBackTap(int x, int y) {
  return x >= gfx->width() - 116 && x < gfx->width() && y >= 0 && y < 48;
}

void showHomeMenu() {
  closeWatchMemory();
  uiMode = UI_MODE_HOME;
  touchHeld = false;
  touchDown = false;
  wifiUiTouchDown = false;
  direction = offset = 0;
  wheelCanvas.reset();
  statusText = "";
  lastRenderedClockMinute = -1;
  renderCurrentUi();
}

void handleHomeTouch() {
  const uint32_t now = millis();
  animateWheel(now);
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
  if (direction != 0) return;

  const int dy = lastY - startY;
  if (abs(dy) >= TOUCH_SWIPE_THRESHOLD_PX && abs(dy) > abs(lastX - startX)) {
    direction = dy < 0 ? 1 : -1;
    menuSelection = wrapItem(menuSelection + direction);
    offset = direction * menuSpacing;
    animationStarted = lastFrame = now;
    wheelCanvas.reset(new (std::nothrow) Arduino_Canvas(gfx->width(), wheelBandHeight, nullptr));
    if (wheelCanvas && !wheelCanvas->begin()) wheelCanvas.reset();
    return;
  }
  if (maxTravel > tapTravel) return;
  const int tapX = (startX + lastX) / 2;
  const int tapY = (startY + lastY) / 2;
  for (int row = -1; row <= 1; ++row) {
    const int rowTop = wheelCenter() + row * menuSpacing - menuSpacing / 2;
    if (tapY < rowTop || tapY >= rowTop + menuSpacing ||
        tapX < tapMargin || tapX >= gfx->width() - tapMargin) continue;
    menuSelection = wrapItem(menuSelection + row);
    switch (menuSelection) {
      case 0: startWiFiSelection(); break;
      case 1:
        uiMode = UI_MODE_CHAT;
        showIdlePrompt();
        break;
      case 2: openWatchMemory(true); break;
      case 3: openWatchMemory(false); break;
    }
    return;
  }
}
