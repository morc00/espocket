/*
 * First thing to flash: prints the link and all channels. No motors involved.
 */
#include <EspNowRC.h>

const char *BIND_PHRASE = "my bind phrase"; // same as flashed on the radio
const uint8_t MODEL_ID = 5;                 // "Receiver" number of the model in EdgeTX

EspNowRC rc;

void setup()
{
  Serial.begin(115200);
  rc.setName("Monitor");
  rc.setStatus("Hello Pocket");
  if (!rc.begin(BIND_PHRASE, MODEL_ID))
    Serial.println("ESP-NOW did not start");
}

void loop()
{
  rc.update();

  static uint32_t last = 0;
  if (millis() - last < 200)
    return;
  last = millis();

  if (!rc.connected())
  {
    Serial.println("searching...");
    return;
  }
  Serial.printf("LQ %3u%%  RSSI %4d  %s ", rc.linkQuality(), rc.rssi(), rc.armed() ? "ARMED" : "safe ");
  for (uint8_t ch = 1; ch <= 8; ch++)
    Serial.printf(" %4u", rc.us(ch, 0));
  Serial.println();
}
