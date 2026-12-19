#include "devEspNow.h"

#if defined(PLATFORM_ESP32) && defined(TARGET_TX)

#include "BindPhrase.h"
#include "CRSFRouter.h"
#include "EspNowTxCore.h"
#include "OTA.h"
#include "POWERMGNT.h"
#include "common.h"
#include "config.h"
#include "handset.h"
#include "helpers.h"
#include "hwTimer.h"
#include "logging.h"
#include "rxtx_intf.h"

#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <nvs.h>

extern TxConfig config;
extern volatile bool busyTransmitting;

using namespace espnowlink;

namespace
{

constexpr uint8_t BROADCAST_MAC[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
constexpr uint32_t STICKS_STALE_US = 150000; // stop sending if the handset stops talking to us
constexpr uint32_t HANDSET_TLM_INTERVAL_MS = 200;
constexpr uint8_t RATES_HZ[] = {25, 50, 100};
constexpr int8_t POWERS_QDBM[] = {34, 60, 78};  // 8.5, 15, 19.5dBm in 0.25dBm steps
constexpr uint8_t POWERS_CRSF[] = {1, 2, 3};    // nearest CRSF power enum: 10, 25, 100mW

// Per model, by the Receiver number set in EdgeTX
struct Settings
{
    uint8_t botId;       // 0..63, or BOT_ID_AUTO to use the Receiver number
    uint8_t wifiChannel; // 1..11
    uint8_t rateIdx;
    uint8_t powerIdx;
    char phrase[EspNowLink::MAX_PHRASE + 1]; // empty = the bind phrase ExpressLRS was flashed with
};
constexpr uint8_t BOT_ID_AUTO = 255;
constexpr uint8_t BOT_ID_MAX = 63;
const Settings DEFAULTS = {BOT_ID_AUTO, 6, 1, 2, ""};

Settings settings = DEFAULTS;
TxCore core;

bool espNowSelected = false;  // the protocol, read once at boot
bool elrsWasLinked = false;   // a receiver was seen since the module started
bool modelKnown = false;      // the handset told us the model
uint8_t receiverNumber = 0;
bool radioRunning = false;    // WiFi + ESP-NOW are up
bool wifiFailed = false;
bool leaving = false;         // module is about to reboot
uint32_t nextSendMs = 0;
uint32_t lastHandsetTlmMs = 0;
bool lastLinked = false;

uint8_t effectiveBotId() { return settings.botId == BOT_ID_AUTO ? receiverNumber : settings.botId; }

// ------------------------------------------------------------------- storage
// Kept apart from the ExpressLRS config, which stock firmware therefore never sees.
// Flash is read at boot and otherwise only touched while the ExpressLRS radio is shut down,
// because it stalls both cores.

constexpr char NVS_NAMESPACE[] = "ESPNOW3";
constexpr char KEY_MODE[] = "mode";

bool loadMode()
{
    nvs_handle_t handle;
    if (nvs_open(NVS_NAMESPACE, NVS_READONLY, &handle) != ESP_OK)
        return false; // never used
    uint8_t value = 0;
    const bool on = nvs_get_u8(handle, KEY_MODE, &value) == ESP_OK && value == 1;
    nvs_close(handle);
    return on;
}

bool saveMode(bool on)
{
    nvs_handle_t handle;
    if (nvs_open(NVS_NAMESPACE, NVS_READWRITE, &handle) != ESP_OK)
        return false;
    const bool ok = nvs_set_u8(handle, KEY_MODE, on ? 1 : 0) == ESP_OK && nvs_commit(handle) == ESP_OK;
    nvs_close(handle);
    return ok && loadMode() == on;
}

void makeKey(char *key, size_t size, char what, uint8_t model) { snprintf(key, size, "%c%u", what, model); }

void loadSettings()
{
    settings = DEFAULTS;
    nvs_handle_t handle;
    if (nvs_open(NVS_NAMESPACE, NVS_READONLY, &handle) != ESP_OK)
        return;
    char key[8];
    uint32_t value;
    makeKey(key, sizeof(key), 's', receiverNumber);
    if (nvs_get_u32(handle, key, &value) == ESP_OK)
    {
        const uint8_t botId = value & 0xFF;
        settings.botId = botId <= BOT_ID_MAX ? botId : BOT_ID_AUTO;
        settings.wifiChannel = constrain((value >> 8) & 0xFF, (uint32_t)WIFI_CHANNEL_MIN, (uint32_t)WIFI_CHANNEL_MAX);
        settings.rateIdx = min((value >> 16) & 0xFF, (uint32_t)(ARRAY_SIZE(RATES_HZ) - 1));
        settings.powerIdx = min((value >> 24) & 0xFF, (uint32_t)(ARRAY_SIZE(POWERS_QDBM) - 1));
    }
    makeKey(key, sizeof(key), 'p', receiverNumber);
    size_t length = sizeof(settings.phrase);
    if (nvs_get_str(handle, key, settings.phrase, &length) != ESP_OK)
        settings.phrase[0] = 0;
    nvs_close(handle);
}

bool saveSettings(const Settings &s)
{
    nvs_handle_t handle;
    if (nvs_open(NVS_NAMESPACE, NVS_READWRITE, &handle) != ESP_OK)
        return false;
    const uint32_t value = (uint32_t)s.botId | (uint32_t)s.wifiChannel << 8
                         | (uint32_t)s.rateIdx << 16 | (uint32_t)s.powerIdx << 24;
    char key[8];
    makeKey(key, sizeof(key), 's', receiverNumber);
    bool ok = nvs_set_u32(handle, key, value) == ESP_OK;
    makeKey(key, sizeof(key), 'p', receiverNumber);
    ok = ok && nvs_set_str(handle, key, s.phrase) == ESP_OK;
    ok = ok && nvs_commit(handle) == ESP_OK;
    nvs_close(handle);
    return ok;
}

// -------------------------------------------------------------------- receive
// The callback runs in the WiFi task, so only copy there and do the work on the loop core

struct RxSlot
{
    uint8_t len;
    int8_t rssi;
    uint8_t data[MAX_PACKET];
};
constexpr uint8_t RX_SLOTS = 8;
RxSlot rxSlots[RX_SLOTS];
uint8_t rxHead = 0;
uint8_t rxCount = 0;
portMUX_TYPE rxMux = portMUX_INITIALIZER_UNLOCKED;

// The fixed part of an ESP-NOW frame in front of the payload. IDF 4.4 does not pass the RSSI to
// the callback, but the payload points into the promiscuous packet. Espressif's own esp-now
// component reads it the same way.
constexpr size_t ESPNOW_FRAME_HEADER = 39;

void onReceive(const uint8_t *mac, const uint8_t *data, int len)
{
    (void)mac;
    if (len != (int)sizeof(TlmPacket) || data[0] != PROTO_MAGIC0 || data[1] != PROTO_MAGIC1)
        return;
    const auto rxCtrl = (const wifi_pkt_rx_ctrl_t *)(data - sizeof(wifi_pkt_rx_ctrl_t) - ESPNOW_FRAME_HEADER);
    const int rssi = rxCtrl->rssi;

    portENTER_CRITICAL(&rxMux);
    RxSlot &slot = rxSlots[(rxHead + rxCount) % RX_SLOTS];
    if (rxCount == RX_SLOTS)
        rxHead = (rxHead + 1) % RX_SLOTS; // full, drop the oldest
    else
        rxCount++;
    slot.len = len;
    slot.rssi = (rssi < -10 && rssi > -110) ? rssi : 0;
    memcpy(slot.data, data, len);
    portEXIT_CRITICAL(&rxMux);
}

bool popReceived(RxSlot &out)
{
    portENTER_CRITICAL(&rxMux);
    const bool have = rxCount != 0;
    if (have)
    {
        out = rxSlots[rxHead];
        rxHead = (rxHead + 1) % RX_SLOTS;
        rxCount--;
    }
    portEXIT_CRITICAL(&rxMux);
    return have;
}

// ---------------------------------------------------------------------- radio

void applyRadioSettings()
{
    esp_wifi_set_channel(settings.wifiChannel, WIFI_SECOND_CHAN_NONE);
    esp_wifi_set_max_tx_power(POWERS_QDBM[settings.powerIdx]);
    // Ask the handset to run its mixer in step with our packets
    handset->setPacketInterval(1000000 / RATES_HZ[settings.rateIdx]);
}

bool startRadio()
{
    WiFi.persistent(false);
    if (!WiFi.mode(WIFI_STA))
        return false;
    WiFi.setSleep(false);
    if (esp_now_init() != ESP_OK)
        return false;

    esp_now_peer_info_t peer = {};
    memcpy(peer.peer_addr, BROADCAST_MAC, sizeof(BROADCAST_MAC));
    peer.channel = 0; // whatever channel the radio is on
    peer.ifidx = WIFI_IF_STA;
    if (esp_now_add_peer(&peer) != ESP_OK || esp_now_register_recv_cb(onReceive) != ESP_OK)
    {
        esp_now_deinit();
        return false;
    }
    applyRadioSettings();
    return true;
}

void startSession()
{
    uint8_t uid[6];
    if (settings.phrase[0])
        uidFromBindPhrase(settings.phrase, uid);
    else
        memcpy(uid, UID, sizeof(uid));
    core.begin(uid, effectiveBotId(), (uint16_t)esp_random());
    nextSendMs = millis();
    lastLinked = false;
}

void useModel()
{
    loadSettings();
    startSession();
    if (radioRunning)
        applyRadioSettings();
}

void shutDownElrs()
{
    hwTimer::stop();
    const uint32_t start = millis();
    while (busyTransmitting && millis() - start < 50)
    {
    }
    InBindingMode = false;
    POWERMGNT::setPower(MinPower);
    Radio.End();
    setConnectionState(espnowLink); // the rest is done from timeout()
}

void commitConfig()
{
    // The main loop does not save the config in this state, and the module refuses to reboot
    // while there are unsaved changes. The ExpressLRS radio is off, so saving here is safe.
    if (config.IsModified())
        devicesTriggerEvent(config.Commit());
}

void reboot()
{
    leaving = true;
    commitConfig();
    EspNowLink::stop();
    scheduleRebootTime(400);
}

// ----------------------------------------------------------------------- menu

enum Result : uint8_t
{
    RESULT_OK,
    RESULT_ARMED,
    RESULT_RECEIVER_CONNECTED,
    RESULT_RESTART_RADIO, // a receiver was connected earlier, it may still be listening
    RESULT_SAVE_FAILED,
    RESULT_NOT_NOW,
};

Result selectProtocol(bool espNow)
{
    if (leaving || espNow == espNowSelected)
        return RESULT_OK;
    if (isArmed)
        return RESULT_ARMED;
    if (espNow)
    {
        if (connectionState == connected)
            return RESULT_RECEIVER_CONNECTED;
        // No telemetry does not mean that no aircraft is listening
        if (elrsWasLinked)
            return RESULT_RESTART_RADIO;
        if (connectionState != disconnected && connectionState != awaitingModelId)
            return RESULT_NOT_NOW;
        shutDownElrs(); // before the flash is written
        const bool saved = saveMode(true);
        reboot(); // also if it was not saved, that brings ExpressLRS back
        return saved ? RESULT_OK : RESULT_SAVE_FAILED;
    }
    if (connectionState != espnowLink)
        return RESULT_NOT_NOW;
    if (!saveMode(false))
        return RESULT_SAVE_FAILED;
    reboot();
    return RESULT_OK;
}

Result changeSettings(const Settings &changed)
{
    if (connectionState != espnowLink || leaving || !modelKnown)
        return RESULT_NOT_NOW;
    if (isArmed)
        return RESULT_ARMED;
    const bool newIdentity = changed.botId != settings.botId || strcmp(changed.phrase, settings.phrase) != 0;
    if (!saveSettings(changed))
        return RESULT_SAVE_FAILED;
    settings = changed;
    if (newIdentity)
        startSession();
    if (radioRunning)
        applyRadioSettings();
    return RESULT_OK;
}

Result setField(uint8_t field, uint8_t value)
{
    Settings changed = settings;
    switch (field)
    {
    case 0: changed.botId = value <= BOT_ID_MAX ? value : BOT_ID_AUTO; break;
    case 1: changed.wifiChannel = constrain(value, WIFI_CHANNEL_MIN, WIFI_CHANNEL_MAX); break;
    case 2: changed.rateIdx = min(value, (uint8_t)(ARRAY_SIZE(RATES_HZ) - 1)); break;
    case 3: changed.powerIdx = min(value, (uint8_t)(ARRAY_SIZE(POWERS_QDBM) - 1)); break;
    default: return RESULT_NOT_NOW;
    }
    return changeSettings(changed);
}

Result setPhrase(const uint8_t *text, size_t length)
{
    Settings changed = settings;
    if (length > EspNowLink::MAX_PHRASE)
        return RESULT_NOT_NOW;
    size_t n = 0;
    while (n < length && text[n] >= ' ' && text[n] <= '~')
    {
        changed.phrase[n] = text[n];
        n++;
    }
    changed.phrase[n] = 0;
    return changeSettings(changed);
}

void sendToHandset(crsf_addr_e origin, const uint8_t *payload, uint8_t length)
{
    uint8_t frame[CRSF_MAX_PACKET_LEN];
    memcpy(frame + sizeof(crsf_ext_header_t), payload, length);
    crsfRouter.SetExtendedHeaderAndCrc((crsf_ext_header_t *)frame, CRSF_FRAMETYPE_PARAMETER_SETTINGS_ENTRY,
                                       CRSF_EXT_FRAME_SIZE(length), origin, CRSF_ADDRESS_CRSF_TRANSMITTER);
    crsfRouter.deliverMessageTo(origin, (crsf_header_t *)frame);
}

void sendState(crsf_addr_e origin, Result result)
{
    const uint32_t now = millis();
    const bool running = connectionState == espnowLink && !leaving;
    const bool linked = running && core.linked(now);
    uint8_t p[14 + sizeof(TlmPacket::name) + 1] = {EspNowLink::MENU_FIELD_ID, 'S'};
    p[2] = (espNowSelected ? 1 : 0) | (linked ? 2 : 0) | (isArmed ? 4 : 0)
         | (running && core.wrongModel(now) ? 8 : 0) | (wifiFailed ? 16 : 0) | (leaving ? 32 : 0)
         | (connectionState == connected ? 64 : 0) | (modelKnown ? 128 : 0);
    p[3] = result;
    p[4] = receiverNumber;
    p[5] = settings.botId;
    p[6] = effectiveBotId();
    p[7] = settings.wifiChannel;
    p[8] = settings.rateIdx;
    p[9] = settings.powerIdx;
    p[10] = core.wrongModelId();
    p[11] = linked ? core.telemetry().uplinkLq : 0;
    p[12] = strlen(settings.phrase);
    p[13] = 0;
    if (linked)
        unpackText((char *)p + 14, core.telemetry().name, sizeof(TlmPacket::name));
    sendToHandset(origin, p, sizeof(p));
}

void sendPhrase(crsf_addr_e origin)
{
    uint8_t p[2 + EspNowLink::MAX_PHRASE + 1] = {EspNowLink::MENU_FIELD_ID, 'P'};
    strcpy((char *)p + 2, settings.phrase);
    sendToHandset(origin, p, 2 + strlen(settings.phrase) + 1);
}

// ---------------------------------------------------------- handset telemetry

void sendTelemetryToHandset(uint32_t now)
{
    const bool linked = core.linked(now);
    const TlmPacket &bot = core.telemetry();

    linkStats.uplink_RSSI_1 = linked && bot.uplinkRssi < 0 ? -bot.uplinkRssi : 0;
    linkStats.uplink_RSSI_2 = 0;
    linkStats.uplink_Link_quality = linked ? bot.uplinkLq : 0;
    linkStats.uplink_SNR = 0;
    linkStats.active_antenna = 0;
    linkStats.rf_Mode = 0;
    linkStats.uplink_TX_Power = POWERS_CRSF[settings.powerIdx];
    linkStats.downlink_RSSI_1 = linked && core.getDownlinkRssi() < 0 ? -core.getDownlinkRssi() : 0;
    linkStats.downlink_Link_quality = linked ? core.getDownlinkLq() : 0;
    linkStats.downlink_SNR = 0;

    CRSF_MK_FRAME_T(crsfLinkStatistics_t) statsFrame;
    crsfRouter.makeLinkStatisticsPacket(&statsFrame.h);
    crsfRouter.deliverMessageTo(CRSF_ADDRESS_RADIO_TRANSMITTER, &statsFrame.h);

    if (!linked)
        return;

    if (bot.flags & TLM_BATTERY)
    {
        CRSF_MK_FRAME_T(crsf_sensor_battery_t) batteryFrame = {};
        batteryFrame.p.voltage = htobe16(bot.batteryMv / 100);
        batteryFrame.p.current = htobe16(bot.batteryCa / 10);
        batteryFrame.p.capacity = htobe24(bot.batteryMah);
        batteryFrame.p.remaining = bot.batteryPct;
        crsfRouter.SetHeaderAndCrc(&batteryFrame.h, CRSF_FRAMETYPE_BATTERY_SENSOR, CRSF_FRAME_SIZE(sizeof(crsf_sensor_battery_t)));
        crsfRouter.deliverMessageTo(CRSF_ADDRESS_RADIO_TRANSMITTER, &batteryFrame.h);
    }

    // Shown by EdgeTX as the FM (flight mode) sensor
    CRSF_MK_FRAME_T(crsf_flight_mode_t) statusFrame = {};
    unpackText(statusFrame.p.flight_mode, bot.status, sizeof(bot.status));
    crsfRouter.SetHeaderAndCrc(&statusFrame.h, CRSF_FRAMETYPE_FLIGHT_MODE, CRSF_FRAME_SIZE(sizeof(crsf_flight_mode_t)));
    crsfRouter.deliverMessageTo(CRSF_ADDRESS_RADIO_TRANSMITTER, &statusFrame.h);
}

// --------------------------------------------------------------------- device

int start()
{
    espNowSelected = loadMode();
    return DURATION_NEVER;
}

int event()
{
    if (connectionState == connected)
        elrsWasLinked = true;
    return connectionState == espnowLink ? DURATION_IMMEDIATELY : DURATION_NEVER;
}

int timeout()
{
    if (connectionState != espnowLink)
        return DURATION_NEVER;
    if (leaving)
    {
        commitConfig(); // anything changed at the last moment would block the reboot
        return 20;
    }

    if (!radioRunning)
    {
        radioRunning = startRadio();
        if (!radioRunning)
        {
            ERRLN("ESP-NOW start failed");
            wifiFailed = true;
            return 1000;
        }
        wifiFailed = false;
    }

    const uint32_t now = millis();

    RxSlot slot;
    while (popReceived(slot))
        core.onPacket(slot.data, slot.len, slot.rssi, now);

    const uint32_t period = 1000 / RATES_HZ[settings.rateIdx];
    if ((int32_t)(now - nextSendMs) >= 0)
    {
        nextSendMs += period;
        if ((int32_t)(now - nextSendMs) >= 0)
            nextSendMs = now + period; // fell behind, do not send a burst

        // If the handset goes quiet then so do we, which makes the bot fail safe
        if (modelKnown && micros() - handset->GetRCdataLastRecv() < STICKS_STALE_US)
        {
            RcPacket packet;
            const size_t len = core.buildRc(packet, ChannelData, isArmed, settings.wifiChannel, RATES_HZ[settings.rateIdx]);
            if (esp_now_send(BROADCAST_MAC, (const uint8_t *)&packet, len) == ESP_OK)
                handset->JustSentRFpacket();
        }
    }

    const bool linked = core.linked(now);
    if (linked != lastLinked || now - lastHandsetTlmMs >= HANDSET_TLM_INTERVAL_MS)
    {
        lastLinked = linked;
        lastHandsetTlmMs = now;
        sendTelemetryToHandset(now);
        commitConfig();
    }
    return 1;
}

} // namespace

bool EspNowLink::takeOver()
{
    if (connectionState == espnowLink)
        return true; // already running, or about to reboot with the radio shut down
    if (!espNowSelected)
        return false;
    if (connectionState == noCrossfire || connectionState < MODE_STATES)
    {
        shutDownElrs();
        useModel();
    }
    return true;
}

void EspNowLink::setModel(const uint8_t modelId)
{
    const uint8_t number = modelId <= BOT_ID_MAX ? modelId : 0;
    const bool changed = !modelKnown || number != receiverNumber;
    receiverNumber = number;
    modelKnown = true;
    if (changed && connectionState == espnowLink && !leaving)
        useModel();
}

void EspNowLink::handleMenuRequest(const crsf_ext_header_t *message)
{
    // payload: MENU_FIELD_ID, command, arguments. frame_size counts type, addresses and CRC too.
    const int length = (int)message->frame_size - 4;
    const uint8_t *payload = message->payload;
    const crsf_addr_e origin = message->orig_addr;
    if (length < 2)
        return;
    Result result = RESULT_OK;
    switch (payload[1])
    {
    case 'S':
        break;
    case 'M':
        result = length >= 3 ? selectProtocol(payload[2] == 1) : RESULT_NOT_NOW;
        break;
    case 'F':
        result = length >= 4 ? setField(payload[2], payload[3]) : RESULT_NOT_NOW;
        break;
    case 'W':
        result = setPhrase(payload + 2, length - 2);
        break;
    case 'P':
        sendPhrase(origin);
        return;
    default:
        return;
    }
    sendState(origin, result);
}

void EspNowLink::stop()
{
    if (!radioRunning)
        return;
    radioRunning = false;
    esp_now_unregister_recv_cb();
    esp_now_deinit();
    WiFi.mode(WIFI_OFF);
}

device_t EspNow_device = {
    .initialize = nullptr,
    .start = start,
    .event = event,
    .timeout = timeout,
    .subscribe = EVENT_CONNECTION_CHANGED,
};

#endif
