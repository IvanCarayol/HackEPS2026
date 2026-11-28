#include <Arduino_GFX_Library.h>
#include "../../watch_chatbot/pin_config.h"

static Arduino_ESP32QSPI bus(LCD_CS, LCD_SCLK, LCD_SDIO0, LCD_SDIO1, LCD_SDIO2, LCD_SDIO3);
static Arduino_CO5300 panel(&bus, LCD_RESET, 0, LCD_WIDTH, LCD_HEIGHT, 22, 0, 0, 0);
// The A glyph from VallChatSans3 in commit 957632e.
static uint8_t pixels[] = {0x03, 0xE0, 0x01, 0xF0, 0x00, 0xFC, 0x00, 0xFE, 0x00, 0x7F, 0x00, 0x7B, 0xC0, 0x38, 0xE0, 0x1C, 0x70, 0x1E, 0x3C, 0x1F, 0xFF, 0x0F, 0xFF, 0x87, 0xFF, 0xC7, 0xFF, 0xF3, 0xC0, 0x79, 0xE0, 0x3D, 0xE0, 0x1F};
static GFXglyph glyph[] = {{0, 17, 16, 18, 0, 3}};
static const GFXfont testFont = {pixels, glyph, 'A', 'A', 24};
static Arduino_Canvas sample(180, 48, &panel, 24, 272);

static void label(const char* text, int y) {
  panel.setFont(static_cast<const GFXfont*>(nullptr));
  panel.setTextSize(2);
  panel.setTextColor(RGB565_WHITE, RGB565_BLACK);
  panel.setCursor(24, y);
  panel.print(text);
}

static void sampleText(Arduino_GFX& target, int x, int y) {
  target.setFont(&testFont);
  target.setTextSize(1);
  target.setTextColor(RGB565_WHITE);
  target.setCursor(x, y);
  target.print("AAAAAA");
}

void setup() {
  Serial.begin(115200);
  if (!panel.begin()) {
    Serial.println("CO5300 begin failed");
    return;
  }
  panel.displayOn();
  panel.setBrightness(160);
  panel.fillScreen(RGB565_BLACK);
  label("Fuente nativa x2", 32);
  label("AAAAAA", 72);
  label("Fuente x1 directa", 112);
  const uint32_t started = micros();
  sampleText(panel, 24, 152);
  const uint32_t directUs = micros() - started;
  label("Fuente x1 en canvas", 232);
  if (sample.begin(GFX_SKIP_OUTPUT_BEGIN)) {
    const uint32_t bufferedStarted = micros();
    sample.fillScreen(RGB565_BLACK);
    sampleText(sample, 0, 0);
    sample.flush();
    Serial.printf("font direct_us=%lu buffered_us=%lu\n",
                  (unsigned long)directUs, (unsigned long)(micros() - bufferedStarted));
  } else {
    label("Error de canvas", 272);
  }
  label("Puntos: 1x1 / 2x2", 352);
  for (int i = 0; i < 12; ++i) {
    panel.drawPixel(24 + i * 6, 392, RGB565_WHITE);
    panel.fillRect(196 + i * 6, 392, 2, 2, RGB565_WHITE);
  }
}

void loop() {
  delay(1000);
}
