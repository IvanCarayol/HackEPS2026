#include "watch_app.h"

namespace {
constexpr int TileMargin = 18;
constexpr int TileGap = 12;
constexpr int TileTop = 105;
constexpr int TileHeight = 124;
constexpr const char* TileLabels[] = {"Wi-Fi", "Chat", "Calendario", "Pedidos"};
constexpr int SettingsTop = 375;
constexpr int SettingsHeight = 40;
constexpr int SettingToggleTop = 108;
constexpr int SettingTrainTop = 180;
constexpr int SettingCommandsTop = 252;
constexpr int SettingPricesTop = 324;
constexpr int SettingRowHeight = 62;
constexpr int CommandListTop = 91;
constexpr int CommandRowHeight = 43;
constexpr int PendingCommandsTop = 405;
enum Control { NoControl = -1, Wifi, Chat, Calendar, Orders, Settings, Back, ToggleCapri, TrainCapri, TrainCommands, FeedPrices, TrainPending, CommandRowBase };
bool homeTouchDown = false;
bool commandSettingsOpen = false;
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
  if (uiMode == UI_MODE_SETTINGS) {
    if (isHomeBackTap(x, y)) return Back;
    if (x < TileMargin || x >= gfx->width() - TileMargin) return NoControl;
    if (commandSettingsOpen) {
      if (y >= PendingCommandsTop && y < PendingCommandsTop + 37) return TrainPending;
      if (y >= CommandListTop && y < CommandListTop + localVoiceMenuCount() * CommandRowHeight) {
        const int offset = y - CommandListTop;
        if (offset % CommandRowHeight < CommandRowHeight - 4) {
          return CommandRowBase + offset / CommandRowHeight;
        }
      }
      return NoControl;
    }
    if (y >= SettingToggleTop && y < SettingToggleTop + SettingRowHeight) return ToggleCapri;
    if (y >= SettingTrainTop && y < SettingTrainTop + SettingRowHeight) return TrainCapri;
    if (y >= SettingCommandsTop && y < SettingCommandsTop + SettingRowHeight) return TrainCommands;
    if (y >= SettingPricesTop && y < SettingPricesTop + SettingRowHeight) return FeedPrices;
    return NoControl;
  }
  for (int i = 0; i < 4; ++i) {
    const int left = TileMargin + (i % 2) * (tileWidth() + TileGap);
    const int top = TileTop + (i / 2) * (TileHeight + TileGap);
    if (x >= left && x < left + tileWidth() && y >= top && y < top + TileHeight) return i;
  }
  if (x >= TileMargin && x < gfx->width() - TileMargin &&
      y >= SettingsTop && y < SettingsTop + SettingsHeight) return Settings;
  return NoControl;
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
  const int width = gfx->width() - 2 * TileMargin;
  gfx->fillRoundRect(TileMargin, SettingsTop, width, SettingsHeight, 12, uiColorPanel());
  gfx->drawRoundRect(TileMargin, SettingsTop, width, SettingsHeight, 12, uiColorMutedText());
  printCentered("Ajustes", TileMargin, SettingsTop + 12, width, 2, RGB565_WHITE);
  drawHomeClock();
}

void renderSettingsScreen() {
  const int width = gfx->width() - 2 * TileMargin;
  gfx->fillScreen(uiColorBackground());
  gfx->fillRect(0, 0, gfx->width(), 48, uiColorHeader());
  drawBatteryIndicator();
  drawHomeBackButton();
  printCentered(commandSettingsOpen ? "Comandos locales" : "Ajustes", 0, 61, gfx->width(), 3, RGB565_WHITE);
  if (commandSettingsOpen) {
    for (int i = 0; i < localVoiceMenuCount(); ++i) {
      const int y = CommandListTop + i * CommandRowHeight;
      gfx->fillRoundRect(TileMargin, y, width, CommandRowHeight - 4, 8, uiColorPanel());
      printCentered(localVoiceMenuName(i), TileMargin, y + 12, width - 102, 2, RGB565_WHITE);
      const bool trained = localVoiceMenuTrained(i);
      printCentered(trained ? "Reentrenar" : "Entrenar", TileMargin + width - 102, y + 13, 102, 1,
                    trained ? uiColorAccentBlue() : uiColorAccentPink());
    }
    gfx->fillRoundRect(TileMargin, PendingCommandsTop, width, 37, 8, uiColorPanel());
    printCentered("Entrenar pendientes", TileMargin, PendingCommandsTop + 10, width, 2, uiColorAccentPink());
    printCentered(statusText.substring(0, width / 12), TileMargin, 465, width, 2, statusColor);
    return;
  }

  gfx->fillRoundRect(TileMargin, SettingToggleTop, width, SettingRowHeight, 12, uiColorPanel());
  printCentered("Escucha activa", TileMargin, SettingToggleTop + 14, width, 2, RGB565_WHITE);
  printCentered(capriSettingState(), TileMargin, SettingToggleTop + 36, width, 2, uiColorAccentBlue());

  gfx->fillRoundRect(TileMargin, SettingTrainTop, width, SettingRowHeight, 12, uiColorPanel());
  printCentered("Entrenar Oye Capri", TileMargin, SettingTrainTop + 22, width, 2, uiColorAccentPink());
  gfx->fillRoundRect(TileMargin, SettingCommandsTop, width, SettingRowHeight, 12, uiColorPanel());
  printCentered("Comandos locales", TileMargin, SettingCommandsTop + 22, width, 2, uiColorAccentPink());
  gfx->fillRoundRect(TileMargin, SettingPricesTop, width, SettingRowHeight, 12, uiColorPanel());
  printCentered("Precios por kilo", TileMargin, SettingPricesTop + 22, width, 2, RGB565_WHITE);
  if (!statusText.isEmpty()) {
    printCentered(statusText.substring(0, width / 12), TileMargin, 428, width, 2, statusColor);
  }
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
  commandSettingsOpen = false;
  statusText = "";
  lastRenderedClockMinute = -1;
  renderCurrentUi();
}

void openLocalVoiceMenu(LocalVoiceMenu menu) {
  closeWatchMemory();
  statusText = "";
  switch (menu) {
    case LocalVoiceMenu::Wifi:
      startWiFiSelection();
      break;
    case LocalVoiceMenu::Chat:
      uiMode = UI_MODE_CHAT;
      showIdlePrompt();
      break;
    case LocalVoiceMenu::Calendar:
    case LocalVoiceMenu::Orders:
      uiMode = UI_MODE_HOME;
      openWatchMemory(menu == LocalVoiceMenu::Calendar);
      break;
    case LocalVoiceMenu::Settings:
      pauseCapriListening();
      commandSettingsOpen = false;
      uiMode = UI_MODE_SETTINGS;
      renderCurrentUi();
      break;
    case LocalVoiceMenu::KilosChart:
    case LocalVoiceMenu::CostChart:
      openOrderChart(menu == LocalVoiceMenu::CostChart);
      break;
    case LocalVoiceMenu::None:
      break;
  }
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
  if (commandSettingsOpen && homeTile >= CommandRowBase) {
    trainLocalVoiceMenus(homeTile - CommandRowBase);
    return;
  }
  switch (homeTile) {
    case Wifi:
      openLocalVoiceMenu(LocalVoiceMenu::Wifi);
      break;
    case Chat:
      openLocalVoiceMenu(LocalVoiceMenu::Chat);
      break;
    case Calendar:
      openLocalVoiceMenu(LocalVoiceMenu::Calendar);
      break;
    case Orders:
      openLocalVoiceMenu(LocalVoiceMenu::Orders);
      break;
    case Settings:
      openLocalVoiceMenu(LocalVoiceMenu::Settings);
      break;
    case Back:
      if (commandSettingsOpen) {
        cancelLocalVoiceTraining();
        commandSettingsOpen = false;
        statusText = "";
        renderCurrentUi();
      } else {
        showHomeMenu();
      }
      break;
    case ToggleCapri:
      toggleCapriListening(false);
      break;
    case TrainCapri:
      toggleCapriListening(true);
      break;
    case TrainCommands:
      commandSettingsOpen = true;
      statusText = "";
      renderCurrentUi();
      break;
    case TrainPending:
      trainLocalVoiceMenus();
      break;
    case FeedPrices:
      openFeedPrices();
      break;
  }
}
