# How it works

## One protocol at a time

The TX module reads once at boot whether to run ExpressLRS or ESP-NOW. Changing it goes through a
reboot, so a model change or lost telemetry cannot stop a running ExpressLRS transmitter. In ESP-NOW
mode the SX1280 radio is shut down and the ESP32's own WiFi radio is used.

## Changes to ExpressLRS

Based on tag [4.1.0](https://github.com/ExpressLRS/ExpressLRS/releases/tag/4.1.0). The full diff is in
[elrs-4.1.0.patch](elrs-4.1.0.patch). New code is in `firmware/src/lib/EspNowLink`. Small hooks were
added in:

- `src/tx_main.cpp`: do not start, bind or re-power the ExpressLRS radio in ESP-NOW mode
- `lib/tx-crsf/TXModuleEndpoint.cpp`: model number and requests of the RF Link script
- `lib/tx-crsf/TXModuleParameters.cpp`: free the WiFi radio before WiFi update or BLE
- `lib/Backpack/devBackpack.cpp`: backpack off in ESP-NOW mode
- `include/common.h`: one new state

The radio driver, frequency hopping, packet format and timing files are unmodified.

## Packets

Broadcast ESP-NOW frames, no pairing and no MAC addresses. `EspNowProto.h` defines them and is the
same file in the firmware and the bot library.

| | Radio to bot | Bot to radio |
|---|---|---|
| Rate | 25, 50 or 100 Hz | up to 10 Hz |
| Content | 16 channels, arm flag, bot ID | link quality, RSSI, battery, name, status |

The bind phrase becomes a 6 byte UID in the same way as in ExpressLRS. The UID keys a SipHash-2-4 tag
on every packet. A bot obeys only packets with a valid tag, its own ID and a rising sequence number.
It finds the WiFi channel by itself, and fails safe after 300 ms without a packet.

## Tests

`python3 tests/run.py` runs the radio and bot code against each other with packet loss, replay, wrong
phrase, wrong ID and timer rollover.
