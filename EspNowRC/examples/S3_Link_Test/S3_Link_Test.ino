/*
 * ESP-NOW link test for an ESP32-S3 N16R8 DevKit and the RadioMaster Pocket (firmware v3).
 * No motors, nothing to wire. Needs the EspNowRC library (EspNowRC.zip).
 *
 * LED:  red = searching, blue = linked, green = linked and armed
 * Pocket: the bot name "S3 Test" appears in RF Link > ESP-NOW, and the FM sensor shows CH1.
 */
#include <EspNowRC.h>

// ---------- must match RF Link > ESP-NOW on the Pocket ----------
const char *PHRASE = "my bot";  // Phrase, capitals and spaces count
const uint8_t BOT_ID = 5;       // Bot ID
// ----------------------------------------------------------------

const uint8_t LED_PIN = 48;     // some boards use 38, change it if the LED stays dark

EspNowRC rc;

void led(uint8_t r, uint8_t g, uint8_t b)
{
  static uint32_t last = 0xFFFFFFFF;
  const uint32_t color = (uint32_t)r << 16 | (uint32_t)g << 8 | b;
  if (color != last)
  {
    last = color;
    neopixelWrite(LED_PIN, r, g, b);
  }
}

void setup()
{
  Serial.begin(115200);
  delay(1500); // time for the USB port to come up
  Serial.println("\nESP-NOW link test");

  rc.setName("S3 Test");
  if (!rc.begin(PHRASE, BOT_ID))
  {
    Serial.println("ESP-NOW did not start");
    while (true)
      delay(1000);
  }
  Serial.printf("Phrase \"%s\", bot ID %u\n", PHRASE, BOT_ID);
}

void loop()
{
  rc.update();

  static bool wasConnected = false;
  if (rc.connected() != wasConnected)
  {
    wasConnected = rc.connected();
    Serial.println(wasConnected ? ">>> LINKED" : ">>> LINK LOST (failsafe)");
  }

  if (!rc.connected())
    led(20, 0, 0);
  else if (rc.armed())
    led(0, 20, 0);
  else
    led(0, 0, 20);

  static uint32_t lastPrint = 0;
  if (millis() - lastPrint < 200)
    return;
  lastPrint = millis();

  if (!rc.connected())
  {
    Serial.println("searching...");
    return;
  }

  // Sent back to the Pocket, so you can see that both directions work
  char text[16];
  snprintf(text, sizeof(text), "CH1 %u", rc.us(1, 0));
  rc.setStatus(text);

  Serial.printf("\nLQ %u%%  RSSI %d dBm  %s\n", rc.linkQuality(), rc.rssi(), rc.armed() ? "ARMED" : "safe");
  for (uint8_t ch = 1; ch <= 16; ch++)
    Serial.printf("CH%-2u %4u%s", ch, rc.us(ch, 0), ch % 8 == 0 ? "\n" : "   ");
}
