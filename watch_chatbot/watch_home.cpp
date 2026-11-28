#include "watch_app.h"
#include "FreeSansBold10pt7b.h"
#include <cmath>
#include <memory>
#include <new>

namespace {
constexpr const char* menuLabels[] = {"Wi-Fi", "Chat", "Calendario", "Pedidos"};
constexpr int menuCount = sizeof(menuLabels) / sizeof(menuLabels[0]);
constexpr int menuSpacing = 76;
constexpr int wheelRadius = menuSpacing * 3 / 2 + 26;
constexpr int wheelBandHeight = wheelRadius / 2;
constexpr uint32_t animationMs = 210;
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
    const int y = centerY + position - 26;
    if (y + 52 <= top || y >= top + height) {
      continue;
    }
    const int width = target->width() - 2 * inset;
    const bool centered = distance < menuSpacing / 2;
    const uint16_t color = centered ? uiColorAccentBlue() : uiColorPanel();
    const uint16_t ink = centered ? uiColorBackground() : uiColorMutedText();
    target->fillRoundRect(inset, y, width, 52, 24, color);
    target->setFont(&FreeSansBold10pt7b);
    target->setTextSize(centered ? 2 : 1);
    target->setTextWrap(false);
    target->setTextColor(ink);
    int16_t textX, textY;
    uint16_t textWidth, textHeight;
    target->getTextBounds(menuLabels[index], 0, 0, &textX, &textY, &textWidth, &textHeight);
    target->setCursor(centerX - textWidth / 2 - textX, y + (52 - textHeight) / 2 - textY);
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
  if (direction == 0 || now - lastFrame < 16) return;
  lastFrame = now;
  const uint32_t elapsed = now - animationStarted;
  const float t = static_cast<float>(min(elapsed, animationMs)) / animationMs;
  const float eased = t * t * (3.0f - 2.0f * t);
  const int next = std::lround(direction * menuSpacing * (1.0f - eased));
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
  drawCenteredLine(currentSpainTimeText(), 58, uiColorAccentBlue(), 5);
}

void renderHomeScreen() {
  if (screenLocked) return;
  gfx->fillScreen(uiColorBackground());
  gfx->fillRect(0, 0, gfx->width(), 48, uiColorHeader());
  useUiTextStyle(uiColorAccentPink());
  gfx->setCursor(16, 15);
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
  useUiTextStyle(uiColorAccentBlue());
  gfx->setCursor(x + 13, 16);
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
  if (maxTravel > TOUCH_HOLD_MOVE_TOLERANCE_PX) return;
  for (int row = -1; row <= 1; ++row) {
    const int distance = abs(row * menuSpacing);
    const int inset = 16 + distance * distance / 320;
    if (abs(lastY - wheelCenter() - row * menuSpacing) > 26 ||
        lastX < inset || lastX >= gfx->width() - inset) continue;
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
