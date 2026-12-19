#include "EspNowRC.h"
#include "BindPhrase.h"

#if defined(ESP32)
#include <WiFi.h>
#include <esp_idf_version.h>
#include <esp_now.h>
#include <esp_wifi.h>
#elif defined(ESP8266)
#include <ESP8266WiFi.h>
extern "C" {
#include <espnow.h>
#include <user_interface.h>
}
#else
#error "EspNowRC needs an ESP32 or ESP8266"
#endif

using namespace espnowlink;

namespace {

uint8_t BROADCAST_MAC[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};

// ------------------------------------------------------------------ receiving
// The callback runs in the WiFi task, so only copy there and do the work in update()

struct RxSlot
{
    uint8_t len;
    int8_t rssi;
    uint8_t data[MAX_PACKET];
};
const uint8_t RX_SLOTS = 8;
RxSlot rxSlots[RX_SLOTS];
volatile uint8_t rxHead = 0;
volatile uint8_t rxCount = 0;

#if defined(ESP32)
portMUX_TYPE rxMux = portMUX_INITIALIZER_UNLOCKED;
#define RX_LOCK() portENTER_CRITICAL(&rxMux)
#define RX_UNLOCK() portEXIT_CRITICAL(&rxMux)
#else
// On the ESP8266 the callback cannot interrupt loop() code
#define RX_LOCK()
#define RX_UNLOCK()
#endif

void store(const uint8_t *data, int len, int rssi)
{
    if (len <= 0 || len > (int)MAX_PACKET || data[0] != PROTO_MAGIC0 || data[1] != PROTO_MAGIC1)
        return;
    RX_LOCK();
    RxSlot &slot = rxSlots[(rxHead + rxCount) % RX_SLOTS];
    if (rxCount == RX_SLOTS)
        rxHead = (rxHead + 1) % RX_SLOTS; // full, drop the oldest
    else
        rxCount = rxCount + 1;
    slot.len = (uint8_t)len;
    slot.rssi = (rssi < -10 && rssi > -110) ? (int8_t)rssi : 0;
    memcpy(slot.data, data, len);
    RX_UNLOCK();
}

bool take(RxSlot &out)
{
    RX_LOCK();
    const bool have = rxCount != 0;
    if (have)
    {
        out = rxSlots[rxHead];
        rxHead = (rxHead + 1) % RX_SLOTS;
        rxCount = rxCount - 1;
    }
    RX_UNLOCK();
    return have;
}

#if defined(ESP8266)
void onReceive(uint8_t *mac, uint8_t *data, uint8_t len)
{
    (void)mac;
    store(data, len, 0);
}
#elif ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(5, 0, 1)
void onReceive(const esp_now_recv_info_t *info, const uint8_t *data, int len)
{
    store(data, len, info->rx_ctrl ? info->rx_ctrl->rssi : 0);
}
#else
void onReceive(const uint8_t *mac, const uint8_t *data, int len)
{
    (void)mac;
    // Arduino core 2.x does not pass the RSSI, but the data points into the received frame,
    // 39 bytes of ESP-NOW header after the radio's receive info
    const wifi_pkt_rx_ctrl_t *rx = (const wifi_pkt_rx_ctrl_t *)(data - 39 - sizeof(wifi_pkt_rx_ctrl_t));
    store(data, len, rx->rssi);
}
#endif

} // namespace

bool EspNowRC::begin(const char *bindPhrase, uint8_t modelId, uint8_t wifiChannel)
{
    uint8_t uid[6];
    uidFromBindPhrase(bindPhrase, uid);

    WiFi.persistent(false);
    if (WiFi.getMode() != WIFI_STA && WiFi.getMode() != WIFI_AP_STA)
        WiFi.mode(WIFI_STA);

    if (wifiChannel == 0)
        WiFi.disconnect(); // a remembered router would pull us to its own channel

    if (esp_now_init() != 0)
        return false;

#if defined(ESP32)
    WiFi.setSleep(false);
    esp_now_peer_info_t peer = {};
    memcpy(peer.peer_addr, BROADCAST_MAC, 6);
    peer.channel = 0; // whatever channel the radio is on
    peer.ifidx = WIFI_IF_STA;
    if (esp_now_add_peer(&peer) != ESP_OK || esp_now_register_recv_cb(onReceive) != ESP_OK)
    {
        esp_now_deinit();
        return false;
    }
#else
    WiFi.setSleepMode(WIFI_NONE_SLEEP);
    esp_now_set_self_role(ESP_NOW_ROLE_COMBO);
    esp_now_register_recv_cb(onReceive);
#endif

    if (wifiChannel > WIFI_CHANNEL_MAX)
        wifiChannel = 0;
    core.begin(uid, modelId, wifiChannel, failsafeMs, millis());
    running = true;
    tunedChannel = 0;
    tune(core.currentWifiChannel());
    return true;
}

void EspNowRC::tune(uint8_t wifiChannel)
{
    if (wifiChannel == tunedChannel)
        return;
    tunedChannel = wifiChannel;
    if (WiFi.status() == WL_CONNECTED)
        return; // the router decides the channel
#if defined(ESP32)
    esp_wifi_set_channel(wifiChannel, WIFI_SECOND_CHAN_NONE);
#else
    wifi_set_channel(wifiChannel);
    esp_now_del_peer(BROADCAST_MAC);
    esp_now_add_peer(BROADCAST_MAC, ESP_NOW_ROLE_COMBO, wifiChannel, NULL, 0);
#endif
}

void EspNowRC::update()
{
    if (!running)
        return;

    RxSlot slot;
    while (take(slot))
        core.onPacket(slot.data, slot.len, slot.rssi, millis());

    core.update(millis());
    tune(core.currentWifiChannel());

    TlmPacket packet;
    const size_t len = core.buildTelemetry(packet, millis());
    if (len)
        esp_now_send(BROADCAST_MAC, (uint8_t *)&packet, (int)len);
}

float EspNowRC::axis(uint8_t channel, float deadband) const
{
    if (!core.linked() || channel < 1 || channel > NUM_CHANNELS)
        return 0;
    float v = ((int)core.raw(channel - 1) - (int)CH_MID) / 819.5f;
    v = constrain(v, -1.0f, 1.0f);
    if (v > -deadband && v < deadband)
        return 0;
    // Start from 0 at the edge of the deadband instead of jumping
    return v > 0 ? (v - deadband) / (1.0f - deadband) : (v + deadband) / (1.0f - deadband);
}

uint8_t EspNowRC::sw(uint8_t channel) const
{
    if (!core.linked() || channel < 1 || channel > NUM_CHANNELS)
        return 0;
    const uint16_t v = core.raw(channel - 1);
    return v < 718 ? 0 : (v > 1265 ? 2 : 1);
}

uint16_t EspNowRC::us(uint8_t channel, uint16_t notConnected) const
{
    if (!core.linked() || channel < 1 || channel > NUM_CHANNELS)
        return notConnected;
    return (uint16_t)(((int32_t)core.raw(channel - 1) - CH_MID) * 5 / 8 + 1500);
}

void EspNowRC::setName(const char *name)
{
    packText(core.telemetry().name, sizeof(TlmPacket::name), name);
}

void EspNowRC::setStatus(const char *status)
{
    packText(core.telemetry().status, sizeof(TlmPacket::status), status);
}

void EspNowRC::setBattery(float volts, float amps, uint16_t usedMah, uint8_t percent)
{
    TlmPacket &t = core.telemetry();
    t.batteryMv = (uint16_t)constrain(volts * 1000.0f, 0.0f, 65535.0f);
    t.batteryCa = (uint16_t)constrain(amps * 100.0f, 0.0f, 65535.0f);
    t.batteryMah = usedMah;
    t.batteryPct = percent > 100 ? 100 : percent;
    t.flags |= TLM_BATTERY;
}
