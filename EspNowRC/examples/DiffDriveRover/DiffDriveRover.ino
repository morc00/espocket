/*
 * Two-motor rover with a TB6612 / L298N style driver (2 direction pins + 1 PWM pin per motor).
 * Change BIND_PHRASE, MODEL_ID and the pins. For an ESP8266, also pick pins that exist on it.
 *
 * Sticks (EdgeTX default AETR order): CH2 = forward/back, CH1 = turn, CH5 = arm
 */
#include <EspNowRC.h>

const char *BIND_PHRASE = "my bind phrase"; // same as flashed on the radio
const uint8_t MODEL_ID = 5;                 // "Receiver" number of the model in EdgeTX

const uint8_t LEFT_PWM = 25, LEFT_IN1 = 26, LEFT_IN2 = 27;
const uint8_t RIGHT_PWM = 33, RIGHT_IN1 = 32, RIGHT_IN2 = 14;

EspNowRC rc;

void motor(uint8_t pwm, uint8_t in1, uint8_t in2, float speed)
{
  speed = constrain(speed, -1.0f, 1.0f);
  digitalWrite(in1, speed > 0);
  digitalWrite(in2, speed < 0);
  analogWrite(pwm, (int)(fabsf(speed) * 255));
}

void drive(float left, float right)
{
  motor(LEFT_PWM, LEFT_IN1, LEFT_IN2, left);
  motor(RIGHT_PWM, RIGHT_IN1, RIGHT_IN2, right);
}

void setup()
{
  Serial.begin(115200);
  const uint8_t pins[] = {LEFT_PWM, LEFT_IN1, LEFT_IN2, RIGHT_PWM, RIGHT_IN1, RIGHT_IN2};
  for (uint8_t pin : pins)
    pinMode(pin, OUTPUT);
#if defined(ESP8266)
  analogWriteRange(255);
#endif
  drive(0, 0);

  rc.setName("Rover");
  if (!rc.begin(BIND_PHRASE, MODEL_ID))
    Serial.println("ESP-NOW did not start");
}

void loop()
{
  rc.update();

  // armed() is false without a signal, so this line is also the failsafe
  if (!rc.armed())
  {
    drive(0, 0);
    rc.setStatus("Disarmed");
    return;
  }

  const float forward = rc.axis(2);
  const float turn = rc.axis(1);
  drive(forward + turn, forward - turn);
  rc.setStatus("Driving");

  // rc.setBattery(analogReadMilliVolts(34) * 11.0f / 1000.0f); // with a 10k:1k divider
}
