#pragma once
/*
 * Bot side of the link: decides which packets to obey, when to fail safe, and which WiFi
 * channel to listen on. No hardware access in here, see EspNowRC.cpp for that.
 */
#include "EspNowProto.h"

namespace espnowlink {

class BotCore
{
public:
    static const uint8_t PACKETS_TO_LINK = 3;     // valid packets in a row before we obey
    static const uint32_t CANDIDATE_TIMEOUT_MS = 250;
    static const uint32_t SCAN_DWELL_MS = 150;    // per WiFi channel while searching
    static const uint32_t STAY_AFTER_LOSS_MS = 1000;
    static const uint32_t TLM_INTERVAL_MS = 100;
    static const uint32_t WRONG_MODEL_INTERVAL_MS = 1000;

    // fixedChannel 0 = search all channels
    void begin(const uint8_t uid[6], uint8_t ownModelId, uint8_t fixedChannel, uint32_t failsafe, uint32_t now)
    {
        signer.begin(uid);
        modelId = ownModelId;
        fixed = fixedChannel;
        failsafeMs = failsafe;
        wifiChannel = fixedChannel ? fixedChannel : WIFI_CHANNEL_MIN;
        holdChannelUntil = now + SCAN_DWELL_MS;
        linkedNow = false;
        candidateCount = 0;
        wrongModelPending = false;
    }

    void onPacket(const uint8_t *data, size_t len, int8_t rssi, uint32_t now)
    {
        if (!headerIs(data, len, PKT_RC, sizeof(RcPacket)) || !signer.verify(data, len))
            return;

        RcPacket p;
        memcpy(&p, data, sizeof(p));

        if (p.modelId != modelId)
        {
            // Ours, but for another bot. Tell the radio, so that it can show a mismatch.
            if (!linkedNow && now - lastWrongModelMs >= WRONG_MODEL_INTERVAL_MS)
            {
                wrongModelPending = true;
                replySession = p.session;
            }
            return;
        }

        if (linkedNow)
        {
            // A new session while linked could be a replay, so wait for the failsafe first
            if (p.session != session)
                return;
            const uint32_t gap = p.seq - lastSeq;
            if (gap == 0 || gap > 0x80000000UL)
                return; // duplicate, reordered or replayed
            accept(p, gap, rssi, now);
            return;
        }

        const bool inSequence = candidateCount > 0 && p.session == session
            && now - lastRxMs < CANDIDATE_TIMEOUT_MS
            && p.seq - lastSeq - 1 < 0x7FFFFFFFUL;
        if (!inSequence)
            candidateCount = 0;
        candidateCount++;
        session = p.session;
        lastSeq = p.seq;
        lastRxMs = now;

        // Heard through the overlap of a neighbouring channel? Go to the real one.
        if (!fixed && p.wifiChannel >= WIFI_CHANNEL_MIN && p.wifiChannel <= WIFI_CHANNEL_MAX)
            wifiChannel = p.wifiChannel;
        holdChannelUntil = now + CANDIDATE_TIMEOUT_MS;

        if (candidateCount >= PACKETS_TO_LINK)
        {
            linkedNow = true;
            armAllowed = false; // the arm switch must be seen off after every (re)connect
            lq = 100;
            windowExpected = windowReceived = 0;
            lastTlmMs = now - TLM_INTERVAL_MS;
            accept(p, 1, rssi, now);
        }
    }

    // Call often. Handles failsafe and searching.
    void update(uint32_t now)
    {
        if (linkedNow && now - lastRxMs > failsafeMs)
        {
            linkedNow = false;
            armFlag = false;
            armAllowed = false;
            candidateCount = 0;
            holdChannelUntil = now + STAY_AFTER_LOSS_MS;
        }
        if (!linkedNow && !fixed && (int32_t)(now - holdChannelUntil) >= 0)
        {
            candidateCount = 0;
            wifiChannel = wifiChannel >= WIFI_CHANNEL_MAX ? WIFI_CHANNEL_MIN : wifiChannel + 1;
            holdChannelUntil = now + SCAN_DWELL_MS;
        }
    }

    // Returns the length of the packet to send now, or 0. It is only sent right after a packet
    // from the radio was received, when the radio is certainly not transmitting.
    size_t buildTelemetry(TlmPacket &p, uint32_t now)
    {
        const bool wrongModel = !linkedNow && wrongModelPending;
        if (!wrongModel && !(linkedNow && freshPacket && now - lastTlmMs >= TLM_INTERVAL_MS))
        {
            freshPacket = false;
            return 0;
        }
        freshPacket = false;
        wrongModelPending = false;

        p = tlm;
        fillHeader(p.h, PKT_TLM);
        p.modelId = modelId;
        p.seq = ++tlmSeq;
        if (wrongModel)
        {
            lastWrongModelMs = now;
            p.flags = TLM_WRONG_MODEL;
            p.session = replySession;
            p.uplinkLq = 0;
            p.uplinkRssi = 0;
        }
        else
        {
            lastTlmMs = now;
            p.flags = TLM_LINKED | (tlm.flags & TLM_BATTERY);
            p.session = session;
            p.uplinkLq = lq;
            p.uplinkRssi = rssiDbm;
        }
        signer.sign((uint8_t *)&p, sizeof(p));
        return sizeof(p);
    }

    bool linked() const { return linkedNow; }
    bool armed() const { return linkedNow && armAllowed && armFlag; }
    uint16_t raw(uint8_t index) const { return index < NUM_CHANNELS ? ch[index] : CH_MID; }
    uint8_t linkQuality() const { return linkedNow ? lq : 0; }
    int8_t rssi() const { return linkedNow ? rssiDbm : 0; }
    uint8_t currentWifiChannel() const { return wifiChannel; }

    TlmPacket &telemetry() { return tlm; } // fill in battery, name and status here

private:
    void accept(const RcPacket &p, uint32_t gap, int8_t rssi, uint32_t now)
    {
        for (uint8_t i = 0; i < NUM_CHANNELS; i++)
            ch[i] = p.ch[i];
        armFlag = p.flags & RC_ARMED;
        if (!armFlag)
            armAllowed = true;
        lastSeq = p.seq;
        lastRxMs = now;
        rssiDbm = rssi;
        freshPacket = true;

        // Link quality over about half a second of packets
        windowExpected += gap;
        windowReceived++;
        const uint32_t window = p.rateHz >= 20 ? p.rateHz / 2 : 10;
        if (windowExpected >= window)
        {
            lq = (uint8_t)(windowReceived * 100 / windowExpected);
            windowExpected = windowReceived = 0;
        }
    }

    Signer signer;
    uint8_t modelId = 0;
    uint8_t fixed = 0;
    uint32_t failsafeMs = 300;

    bool linkedNow = false;
    uint8_t candidateCount = 0;
    uint16_t session = 0;
    uint32_t lastSeq = 0;
    uint32_t lastRxMs = 0;
    uint16_t ch[NUM_CHANNELS] = {0};
    bool armFlag = false;
    bool armAllowed = false;

    uint8_t wifiChannel = WIFI_CHANNEL_MIN;
    uint32_t holdChannelUntil = 0;

    uint32_t windowExpected = 0;
    uint32_t windowReceived = 0;
    uint8_t lq = 0;
    int8_t rssiDbm = 0;

    TlmPacket tlm = {};
    uint32_t tlmSeq = 0;
    uint32_t lastTlmMs = 0;
    bool freshPacket = false;
    bool wrongModelPending = false;
    uint32_t lastWrongModelMs = 0;
    uint16_t replySession = 0;
};

} // namespace espnowlink
