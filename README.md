# ESPocket — ESP-NOW on ExpressLRS

Control ESP32 and ESP8266 robots directly from a **RadioMaster Pocket** (ELRS version) over ESP-NOW.
No receiver and no MAC addresses: a bot connects by **bind phrase and ID**, which you edit on the radio.

> [!WARNING]
> Experimental and unofficial. For ground robots, **not for aircraft**. It replaces the firmware of your
> ExpressLRS module. Read the [disclaimer](DISCLAIMER.md) before you flash anything.

> [!NOTE]
> **Hardware: currently only works with the RadioMaster Pocket.** It has only been tested on the
> Pocket's internal 2.4 GHz TX module. Other radios and TX modules are untested and may not work.

![RF Link menu on the Pocket](docs/images/rf-link.png)

## Features

- Switch between External, internal ExpressLRS and internal ESP-NOW from one menu
- 16 channels at 25, 50 or 100 Hz
- Bot ID and phrase per model, edited on the radio
- Telemetry back to the radio: link quality, battery, name and a status text
- Failsafe, and an arm switch that must be seen off after every reconnect
- ExpressLRS 4.1.0 stays available as the default

## Status

| Part | State |
|---|---|
| Protocol and menu logic | Tested in simulation |
| Firmware build for the ESP32 | Earlier version built and flashed on a Pocket, current version not confirmed yet |
| Hardware | RadioMaster Pocket only (internal 2.4 GHz TX) |
| Range, long runs, other radios | Not tested |

## Quick start

1. Flash `firmware/src` with the ExpressLRS Configurator (Local tab) and copy `sdcard/` to the radio.
2. On the radio: SYS > Tools > RF Link > **Int ESP-NOW**, then set Bot ID and Phrase.
3. Install the `EspNowRC` library in the Arduino IDE and flash an example:

```cpp
#include <EspNowRC.h>
EspNowRC rc;

void setup() {
  rc.setName("Rover");
  rc.begin("my bot", 5);            // phrase, bot ID
}

void loop() {
  rc.update();
  if (!rc.armed()) { stopMotors(); return; }   // also false without a signal
  drive(rc.axis(2), rc.axis(1));               // -1.0 .. +1.0
}
```

Full steps: [docs/SETUP.md](docs/SETUP.md). Library reference: [EspNowRC](EspNowRC/README.md).

## Repository

| Folder | Content |
|---|---|
| `firmware/` | ExpressLRS 4.1.0 with the ESP-NOW link added |
| `EspNowRC/` | Arduino library for the bots, with examples |
| `sdcard/` | Scripts for the radio |
| `docs/` | Setup, design notes and the patch against ExpressLRS |
| `tests/` | Protocol test that runs on a PC |

## Credits and licence

`firmware/` is a modified copy of [ExpressLRS](https://github.com/ExpressLRS/ExpressLRS) and includes
the [ExpressLRS targets](https://github.com/ExpressLRS/targets). `elrs.lua` is the unmodified ExpressLRS
script. Thanks to everyone who built them.

Licensed under the [GNU GPL v3](LICENSE), as ExpressLRS is. If you distribute a changed version or a
binary, you must provide its source under the same licence. Files with their own licence notice keep it.
