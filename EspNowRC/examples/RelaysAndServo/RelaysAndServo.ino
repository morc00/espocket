/*
 * "Other things": two relays on switches and a servo on a stick.
 * Servo needs the ESP32Servo library on an ESP32, or the built-in Servo on an ESP8266.
 */
#include <EspNowRC.h>
#if defined(ESP32)
#include <ESP32Servo.h>
#else
#include <Servo.h>
#endif

const char *BIND_PHRASE = "my bind phrase"; // same as flashed on the radio
const uint8_t MODEL_ID = 6;                 // "Receiver" number of the model in EdgeTX

const uint8_t RELAY1 = 4, RELAY2 = 5, SERVO = 13;

EspNowRC rc;
Servo servo;

void setup()
{
  pinMode(RELAY1, OUTPUT);
  pinMode(RELAY2, OUTPUT);
  digitalWrite(RELAY1, LOW);
  digitalWrite(RELAY2, LOW);
  servo.attach(SERVO);
  rc.setName("Relay box");
  rc.begin(BIND_PHRASE, MODEL_ID);
}

void loop()
{
  rc.update();

  // sw() is 0 without a signal, so the relays drop out by themselves
  digitalWrite(RELAY1, rc.sw(6) == 2);
  digitalWrite(RELAY2, rc.sw(7) == 2);
  servo.writeMicroseconds(rc.us(1, 1500)); // go to the middle without a signal

  rc.setStatus(rc.sw(6) == 2 ? "Relay 1 on" : "Relay 1 off");
}
