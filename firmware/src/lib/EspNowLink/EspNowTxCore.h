#pragma once
/*
 * Radio side of the link: builds RC packets and keeps track of the bot that answers.
 * No hardware access in here, see devEspNow.cpp for that.
 */
#include "EspNowProto.h"

namespace espnowlink {

class TxCore
{
public:
    static const uint32_t LINK_TIMEOUT_MS = 1000;
    static const uint32_t WRONG_MODEL_TIMEOUT_MS = 2500;

    void begin(const uint8_t uid[6], uint8_t newModelId, uint16_t newSession)
    {
        signer.begin(uid);
        modelId = newModelId;
        session = newSession;
        seq = 0;
        everLinked = false;
        wrongModelSeen = false;
        memset(&bot, 0, sizeof(bot));
        windowExpected = windowReceived = 0;
        downlinkLq = 0;
        downlinkRssi = 0;
    }

    size_t buildRc(RcPacket &p, const uint32_t *channels, bool armed, uint8_t wifiChannel, uint8_t rateHz)
    {
        fillHeader(p.h, PKT_RC);
        p.modelId = modelId;
        p.flags = armed ? RC_ARMED : 0;
        p.wifiChannel = wifiChannel;
        p.rateHz = rateHz;
        p.session = session;
        p.seq = ++seq;
        for (uint8_t i = 0; i < NUM_CHANNELS; i++)
            p.ch[i] = channels[i] > 2047 ? CH_MID : (uint16_t)channels[i];
        signer.sign((uint8_t *)&p, sizeof(p));
        return sizeof(p);
    }

    // Returns true if this was a valid packet from the bot we are driving
    bool onPacket(const uint8_t *data, size_t len, int8_t rssi, uint32_t now)
    {
        if (!headerIs(data, len, PKT_TLM, sizeof(TlmPacket)) || !signer.verify(data, len))
            return false;

        TlmPacket p;
        memcpy(&p, data, sizeof(p));
        if (p.session != session)
            return false; // answer to somebody else, or an old one

        if (p.modelId != modelId)
        {
            if (p.flags & TLM_WRONG_MODEL)
            {
                wrongModelSeen = true;
                wrongModelMs = now;
                otherModelId = p.modelId;
            }
            return false;
        }
        if (!(p.flags & TLM_LINKED))
            return false;

        const bool wasLinked = linked(now);
        const uint32_t gap = p.seq - bot.seq;
        if (wasLinked && (gap == 0 || gap > 0x80000000UL))
            return false; // duplicate or reordered

        // Downlink quality over a window of about 20 telemetry packets
        windowExpected += (wasLinked && gap < 100) ? gap : 1;
        windowReceived++;
        if (!wasLinked)
            downlinkLq = 100;
        if (windowExpected >= 20)
        {
            downlinkLq = (uint8_t)(windowReceived * 100 / windowExpected);
            windowExpected = windowReceived = 0;
        }

        bot = p;
        downlinkRssi = rssi;
        lastTlmMs = now;
        everLinked = true;
        return true;
    }

    bool linked(uint32_t now) const { return everLinked && now - lastTlmMs < LINK_TIMEOUT_MS; }

    bool wrongModel(uint32_t now) const
    {
        return !linked(now) && wrongModelSeen && now - wrongModelMs < WRONG_MODEL_TIMEOUT_MS;
    }

    uint8_t wrongModelId() const { return otherModelId; }
    const TlmPacket &telemetry() const { return bot; }
    uint8_t getDownlinkLq() const { return downlinkLq; }
    int8_t getDownlinkRssi() const { return downlinkRssi; }
    uint8_t getModelId() const { return modelId; }

private:
    Signer signer;
    uint8_t modelId = 0;
    uint16_t session = 0;
    uint32_t seq = 0;

    TlmPacket bot;
    bool everLinked = false;
    uint32_t lastTlmMs = 0;
    bool wrongModelSeen = false;
    uint32_t wrongModelMs = 0;
    uint8_t otherModelId = 0;
    uint32_t windowExpected = 0;
    uint32_t windowReceived = 0;
    uint8_t downlinkLq = 0;
    int8_t downlinkRssi = 0;
};

} // namespace espnowlink
