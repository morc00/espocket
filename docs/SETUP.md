# Setup

Read the [disclaimer](../DISCLAIMER.md) first. Back up the radio's SD card and note your current
ExpressLRS version and bind phrase.

## 1. Flash the radio

1. Radio: SYS > Hardware > Serial Ports > USB-VCP: **CLI**. Connect USB, choose **USB Serial (VCP)**.
   Windows needs ST's Virtual COM Port driver (STSW-STM32102).
2. ExpressLRS Configurator: turn on **Expert Mode**, open the **Local** tab and select `firmware/src`.
   On Windows keep this repository in a short path such as `C:\elrs`.
3. Device: RadioMaster 2.4 GHz, **RadioMaster Pocket Internal 2.4GHz TX**. Method: **EdgeTXPassthrough**.
   Set your regulatory domain and bind phrase, then flash. The first build takes 10 to 25 minutes.

Your ExpressLRS receivers must be on 4.x. To go back, flash the official release the same way.

## 2. Copy the scripts

Connect the radio as USB storage and copy the contents of `sdcard/` to the root of the SD card.
Delete an old `/SCRIPTS/TOOLS/elrsV3.lua` if there is one.

## 3. Choose the link

SYS > Tools > **RF Link**

| Item | Meaning |
|---|---|
| RF Link | External, Int ELRS or Int ESP-NOW. Only one is on. Changing it restarts the module |
| ExpressLRS | The normal ExpressLRS menu |
| ESP-NOW | Status, bot name, Bot ID, Phrase, WiFi channel, rate and power |

- Bot ID and Phrase are stored per **Receiver** number (Model > Setup > Internal RF). Give every model
  its own number. `Auto` uses that number, `As ELRS` uses the phrase the module was flashed with.
- To save a phrase, turn the wheel one step back from `a` to `[SAVE]`.
- Int ESP-NOW is refused while armed, or once a receiver has connected. Restart the radio first then.
- **While Int ESP-NOW is on, no ExpressLRS aircraft can be controlled, whichever model is selected.**

For the dashboard: Model > Display > Screen 1 > Script > `espbot`.

## 4. Set up a bot

1. Zip the `EspNowRC` folder and add it in the Arduino IDE with Sketch > Include Library > Add .ZIP Library,
   or copy the folder into `Documents/Arduino/libraries`.
2. Flash `S3_Link_Test` (ESP32-S3) or `ChannelMonitor` (any ESP32 or ESP8266) first. No motors needed.
3. Use the same phrase and ID as on the radio.

## Problems

| Symptom | Cause |
|---|---|
| RF Link shows `No module` | Module does not run this firmware, or Internal RF is not CRSF |
| `Searching` | Phrase differs (capitals and spaces count), or the bot is off |
| `Bot ID n` | Phrase is right, but the bot has ID n |
| A channel stays at 1500 | No mix for it, or the channel range is below CH16 |
