#include "watch_app.h"

namespace {
bool chatHistoryClearGestureHandled = false;
bool bootRecordingRequested = false;

void serviceIdleDisplayPower() {
  updateIdleDisplayPower();
  if (!screenLocked && appState == STATE_IDLE && !recordButton.isPressed() &&
      !powerButton.isPressed() && !shouldAvoidSleepForUsb() &&
      millis() - lastInteractionMs >= DEEP_SLEEP_TIMEOUT_MS) {
    USBSerial.println("Auto deep sleep");
    lockScreen();
  }
}

bool handleChatHistoryClearGesture() {
  if (chatHistoryClearGestureHandled) {
    // Ignore both releases so neither button performs its regular action.
    if (!recordButton.isPressed() && !powerButton.isPressed() &&
        !recordButton.releasedEvent && !powerButton.releasedEvent) {
      chatHistoryClearGestureHandled = false;
      return false;
    }
    return true;
  }

  if (appState == STATE_IDLE && recordButton.isPressed() &&
      (powerButton.isPressed() || powerButton.pressedEvent)) {
    clearChatHistory();
    chatHistoryClearGestureHandled = true;
    return true;
  }

  return false;
}
}  // namespace

void requestBootRecording() {
  bootRecordingRequested = true;
}

void initializeWatchApplication() {
  USBSerial.begin(115200);
  delay(500);

  const esp_sleep_wakeup_cause_t wakeCause = esp_sleep_get_wakeup_cause();
  const bool wokeFromDeepSleepButton = (wakeCause == ESP_SLEEP_WAKEUP_EXT0 || wakeCause == ESP_SLEEP_WAKEUP_EXT1);

  rtc_gpio_deinit((gpio_num_t)RECORD_BUTTON_PIN);

  recordButton.begin();
  beginPowerButton();

  if (!gfx->begin()) {
    USBSerial.println("gfx->begin() failed!");
  }

  updateBatteryStatus(true);
  if (!wokeFromDeepSleepButton) {
    showMessage("Iniciando", RGB565_WHITE, 4);
    delay(1000);
  }
  USBSerial.print("FW: ");
  USBSerial.println(FIRMWARE_TAG);
  USBSerial.print("Device ID: ");
  USBSerial.println(DEVICE_ID);
  USBSerial.print("Wake cause: ");
  USBSerial.println((int)wakeCause);
  initTouchController();
  setDisplayPowerState(true);
  loadWiFiCredentials();
  loadChatHistory();
  loadCapriProfile();
  if (configuredWifiSsid.length() > 0) {
    startWiFiBackground();
  }
  showHomeMenu();
  markUserInteraction();

  if (wokeFromDeepSleepButton) {
    USBSerial.println("Despertado desde deep sleep por boton");
    rearmButtonsAfterWake();
  }
}

void runWatchApplicationLoop() {
  recordButton.update();
  updatePowerButton();

  if (recordButton.pressedEvent) {
    markUserInteraction();
    buttonPressStartedMs = millis();
  }

  if (powerButton.pressedEvent) {
    markUserInteraction();
    USBSerial.println("PWR pressed");
  }

  if (buttonsBlockedAfterWake) {
    if (!recordButton.isPressed() && !powerButton.isPressed()) {
      buttonsBlockedAfterWake = false;
      bootVolumeAdjustActive = false;
      powerVolumeAdjustActive = false;
      lastBootVolumeStepMs = 0;
      lastPowerVolumeStepMs = 0;
      USBSerial.println("Wake buttons rearmed");
    }

    serviceBackgroundWiFi();
    maybeAutoConnectConfiguredWifi();
    pollReminderIfNeeded();
    updateBatteryStatus();
    delay(5);
    return;
  }

  if (screenLocked) {
    handleTouchScroll();
    serviceBackgroundWiFi();
    maybeAutoConnectConfiguredWifi();
    pollReminderIfNeeded();

    if (recordButton.pressedEvent || powerButton.pressedEvent) {
      USBSerial.println("Wake by button");
      unlockScreen();
    }
    if (screenLocked && !reminderOverlay.visible) serviceCapriListening();

    updateBatteryStatus();
    delay(5);
    return;
  }

  const bool shortBootOutsideChat =
    recordButton.releasedEvent &&
    (uiMode != UI_MODE_CHAT || watchMemoryOpen() || reminderOverlay.visible) &&
    millis() - buttonPressStartedMs < BUTTON_VOLUME_HOLD_START_MS;
  if (appState == STATE_IDLE && (bootRecordingRequested || shortBootOutsideChat)) {
    bootRecordingRequested = false;
    if (reminderOverlay.visible) dismissReminderOverlay(true);
    closeWatchMemory();
    uiMode = UI_MODE_CHAT;
    USBSerial.println("BOOT: abre Chat para grabar");
    startRecording();
    delay(5);
    return;
  }

  if (reminderOverlay.visible) {
    serviceBackgroundWiFi();
    maybeAutoConnectConfiguredWifi();
    pollReminderIfNeeded();
    serviceReminderToneLoop();

    if (recordButton.releasedEvent) {
      markUserInteraction();
      setStatusMessage("PWR cierra recordatorio", RGB565_YELLOW);
    }

    if (powerButton.releasedEvent) {
      markUserInteraction();
      dismissReminderOverlay(true);
    }

    updateBatteryStatus();
    updateIdleClockDisplay();
    delay(5);
    return;
  }

  if (uiMode == UI_MODE_CHAT && handleChatHistoryClearGesture()) {
    serviceBackgroundWiFi();
    maybeAutoConnectConfiguredWifi();
    pollReminderIfNeeded();
    updateBatteryStatus();
    delay(5);
    return;
  }

  if (watchMemoryOpen()) {
    if (powerButton.releasedEvent) {
      showHomeMenu();
    } else {
      serviceWatchMemory();
    }
    serviceBackgroundWiFi();
    maybeAutoConnectConfiguredWifi();
    pollReminderIfNeeded();
    if (!recordButton.isPressed() && !powerButton.isPressed() && !reminderOverlay.visible) {
      serviceCapriListening();
    }
    if (!reminderOverlay.visible) serviceIdleDisplayPower();
    delay(5);
    return;
  }

  if (uiMode != UI_MODE_CHAT) {
    if (uiMode == UI_MODE_HOME || uiMode == UI_MODE_SETTINGS) {
      handleHomeTouch();
      maybeAutoConnectConfiguredWifi();
      updateIdleClockDisplay();
    } else {
      handleWifiUiTouch();
    }
    serviceBackgroundWiFi();
    pollReminderIfNeeded();
    if (!recordButton.isPressed() && !powerButton.isPressed() && !reminderOverlay.visible) {
      serviceCapriListening();
    }
    if (!watchMemoryOpen()) updateBatteryStatus();
    if (!reminderOverlay.visible) serviceIdleDisplayPower();
    delay(5);
    return;
  }

  handleHeldVolumeButtons();
  handleTouchScroll();
  serviceBackgroundWiFi();
  maybeAutoConnectConfiguredWifi();
  pollReminderIfNeeded();
  if (uiMode != UI_MODE_CHAT || reminderOverlay.visible) {
    delay(5);
    return;
  }

  if (recordButton.releasedEvent) {
    const uint32_t heldMs = millis() - buttonPressStartedMs;
    const bool wasAdjustingVolume = bootVolumeAdjustActive;
    bootVolumeAdjustActive = false;
    lastBootVolumeStepMs = 0;

    if ((wasAdjustingVolume || (appState == STATE_IDLE && heldMs >= BUTTON_VOLUME_HOLD_START_MS)) && appState == STATE_IDLE) {
      markUserInteraction();
      showIdlePrompt();
    } else {
      markUserInteraction();
      handleButtonRelease(heldMs);
    }
  }

  if (powerButton.releasedEvent) {
    USBSerial.println("PWR released");
    const bool wasAdjustingVolume = powerVolumeAdjustActive;
    powerVolumeAdjustActive = false;
    lastPowerVolumeStepMs = 0;

    if (appState == STATE_RECORDING) {
      markUserInteraction();
      cancelRecordingAndDiscard();
      return;
    }

    if (wasAdjustingVolume && appState == STATE_IDLE) {
      markUserInteraction();
      showIdlePrompt();
    }
  }

  if (appState == STATE_RECORDING) {
    captureRecordingChunk();
    if (appState == STATE_UPLOADING) {
      stopRecordingAndUpload();
    } else {
      serviceCapriCommand();
    }
  }

  processCompletedUpload();
  if (!recordButton.isPressed() && !powerButton.isPressed()) serviceCapriListening();

  updateBatteryStatus();
  updateIdleClockDisplay();

  if (!reminderOverlay.visible) serviceIdleDisplayPower();

  delay(5);
}

