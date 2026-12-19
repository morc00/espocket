#pragma once
/*
 * EspNowRC - drive ESP32 / ESP8266 bots from a RadioMaster Pocket (or another ExpressLRS radio
 * with the ESP-NOW link firmware), matched by bind phrase and EdgeTX model ID.
 */
#include <Arduino.h>
#include "EspNowBotCore.h"

class EspNowRC
{
public:
    /**
     * @param bindPhrase   the same phrase the radio was flashed with
     * @param modelId      the "Receiver" number of the model in EdgeTX (0..63)
     * @param wifiChannel  0 = search for the radio. Give a channel (1..11) if the bot also uses
     *                     WiFi, it must then be the channel of the router and of the radio.
     */
    bool begin(const char *bindPhrase, uint8_t modelId, uint8_t wifiChannel = 0);

    /** Call this in every loop(). Do not use long delay()s. */
    void update();

    /** False until the right radio is found, and again when the signal is lost. Stop your motors then. */
    bool connected() const { return core.linked(); }

    /**
     * True if connected and the arm switch is on (CH5 by default, or the arm switch set in EdgeTX).
     * After every connect the switch has to be seen off once, so a bot never starts by itself.
     */
    bool armed() const { return core.armed(); }

    /** Channel 1..16 as -1.0 .. +1.0. Returns 0 when not connected. */
    float axis(uint8_t channel, float deadband = 0.03f) const;

    /** Channel 1..16 as a switch position: 0, 1 or 2. Returns 0 when not connected. */
    uint8_t sw(uint8_t channel) const;

    /** Channel 1..16 in microseconds (988..2012), or notConnected when there is no link. */
    uint16_t us(uint8_t channel, uint16_t notConnected) const;

    /** Uplink quality in % and signal strength in dBm (0 if the chip does not report it). */
    uint8_t linkQuality() const { return core.linkQuality(); }
    int8_t rssi() const { return core.rssi(); }

    /** Stop after this many milliseconds without a packet. Default 300. Call before begin(). */
    void setFailsafeMs(uint16_t ms) { failsafeMs = ms; }

    /** Shown in the ESP-NOW menu of the radio, up to 12 characters. */
    void setName(const char *name);

    /** Shown as the FM sensor and on the telemetry screen, up to 15 characters. */
    void setStatus(const char *status);

    /** Shown as RxBt, Curr, Capa and Bat% on the radio. */
    void setBattery(float volts, float amps = 0, uint16_t usedMah = 0, uint8_t percent = 0);

private:
    espnowlink::BotCore core;
    uint16_t failsafeMs = 300;
    uint8_t tunedChannel = 0;
    bool running = false;

    void tune(uint8_t wifiChannel);
};
