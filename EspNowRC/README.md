# EspNowRC

Experimental, for ground robots only. See the [disclaimer](../DISCLAIMER.md).

Receiver library for ESP32 (Arduino core 2.x and 3.x) and ESP8266 bots, controlled by a
RadioMaster Pocket running the ESP-NOW link firmware.

A bot obeys the radio only when both match:

1. **Bind phrase**: the Phrase set in RF Link > ESP-NOW. `As ELRS` is the phrase the module was flashed with.
2. **Bot ID**: set in RF Link > ESP-NOW on the radio. `Auto` is the Receiver number of the model.

```cpp
#include <EspNowRC.h>
EspNowRC rc;

void setup() {
  rc.setName("Rover");              // shown in the radio's ESP-NOW menu
  rc.begin("my bind phrase", 5);    // phrase, bot ID
}

void loop() {
  rc.update();                      // every loop, no long delay()s
  if (!rc.armed()) { stopMotors(); return; }
  drive(rc.axis(2), rc.axis(1));    // -1.0 .. +1.0
}
```

| Call | Result | Without a link |
|---|---|---|
| `connected()` | right phrase and model, signal present | `false` |
| `armed()` | connected and arm switch on (CH5 by default) | `false` |
| `axis(ch)` | -1.0 .. +1.0 | `0` |
| `sw(ch)` | 0, 1, 2 | `0` |
| `us(ch, x)` | 988 .. 2012 | `x` |
| `setStatus("text")` | 15 characters, FM sensor on the radio | |
| `setBattery(volts, amps, mAh, percent)` | RxBt, Curr, Capa, Bat% on the radio | |

- Failsafe is 300 ms. Change it with `setFailsafeMs()` before `begin()`.
- After every connect the arm switch must be seen off once before `armed()` can become true.
- The bot searches WiFi channels 1 to 11 by itself. If the bot also joins a router, pass that
  router's channel as the third argument of `begin()` and set the same channel on the radio.
- RSSI is not available on the ESP8266.
- The bind phrase keeps your bots apart from other people's. The packets are signed, not encrypted.
