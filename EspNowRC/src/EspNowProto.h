#pragma once
/*
 * ESP-NOW link protocol shared by the ExpressLRS TX module (Pocket) and the bots.
 * The copy in the bot library and the copy in the ExpressLRS tree must be identical.
 *
 * Plain C++11, no Arduino dependency, so it can be unit tested on a PC.
 *
 * Identity works like ExpressLRS:
 *   - bind phrase -> 6 byte UID (MD5 of -DMY_BINDING_PHRASE="phrase", first 6 bytes)
 *   - model ID    -> the "Receiver" number of the model in EdgeTX
 * Every packet carries a SipHash-2-4 tag keyed by the UID, so a packet made with a
 * different bind phrase is dropped. The UID itself is never sent in these packets.
 * This keeps your gear and other people's gear apart; it is not encryption.
 */
#include <stdint.h>
#include <stddef.h>
#include <string.h>

namespace espnowlink {

static const uint8_t PROTO_MAGIC0 = 'E';
static const uint8_t PROTO_MAGIC1 = 'N';
static const uint8_t PROTO_VERSION = 1;

static const uint8_t NUM_CHANNELS = 16;
static const uint8_t WIFI_CHANNEL_MIN = 1;
static const uint8_t WIFI_CHANNEL_MAX = 11;

// Channel values use the CRSF scale: 172 = 988us, 992 = 1500us, 1811 = 2012us
static const uint16_t CH_MIN = 172;
static const uint16_t CH_MID = 992;
static const uint16_t CH_MAX = 1811;

enum PacketType : uint8_t
{
    PKT_RC = 1,  // radio -> bot
    PKT_TLM = 2, // bot -> radio
};

enum RcFlags : uint8_t
{
    RC_ARMED = 1 << 0,
};

enum TlmFlags : uint8_t
{
    TLM_LINKED = 1 << 0,      // this bot is accepting our channels
    TLM_WRONG_MODEL = 1 << 1, // right bind phrase, but the bot has another model ID
    TLM_BATTERY = 1 << 2,     // battery fields are valid
};

struct PacketHeader
{
    uint8_t magic0;
    uint8_t magic1;
    uint8_t version;
    uint8_t type;
} __attribute__((packed));

struct RcPacket
{
    PacketHeader h;
    uint8_t modelId;
    uint8_t flags;
    uint8_t wifiChannel; // neighbouring WiFi channels overlap, this tells the bot the real one
    uint8_t rateHz;
    uint16_t session; // random per start of the link
    uint32_t seq;
    uint16_t ch[NUM_CHANNELS];
    uint8_t tag[8];
} __attribute__((packed));

struct TlmPacket
{
    PacketHeader h;
    uint8_t modelId; // the bot's own model ID
    uint8_t flags;
    uint8_t uplinkLq;   // 0..100 %
    int8_t uplinkRssi;  // dBm, 0 = not available
    uint16_t session;   // session of the radio being answered
    uint32_t seq;
    uint16_t batteryMv;
    uint16_t batteryCa; // current in 10mA steps
    uint16_t batteryMah;
    uint8_t batteryPct;
    char name[12];   // not necessarily null terminated
    char status[15]; // not necessarily null terminated
    uint8_t tag[8];
} __attribute__((packed));

static_assert(sizeof(RcPacket) == 54, "RcPacket layout");
static_assert(sizeof(TlmPacket) == 56, "TlmPacket layout");

static const size_t MAX_PACKET = sizeof(TlmPacket);

// ---------------------------------------------------------------- SipHash-2-4

inline uint64_t rotl64(uint64_t x, int b) { return (x << b) | (x >> (64 - b)); }

inline uint64_t load64le(const uint8_t *p)
{
    uint64_t v = 0;
    for (int i = 7; i >= 0; i--)
        v = (v << 8) | p[i];
    return v;
}

inline void sipRound(uint64_t &v0, uint64_t &v1, uint64_t &v2, uint64_t &v3)
{
    v0 += v1; v1 = rotl64(v1, 13); v1 ^= v0; v0 = rotl64(v0, 32);
    v2 += v3; v3 = rotl64(v3, 16); v3 ^= v2;
    v0 += v3; v3 = rotl64(v3, 21); v3 ^= v0;
    v2 += v1; v1 = rotl64(v1, 17); v1 ^= v2; v2 = rotl64(v2, 32);
}

inline uint64_t sipHash24(const uint8_t key[16], const uint8_t *data, size_t len)
{
    const uint64_t k0 = load64le(key);
    const uint64_t k1 = load64le(key + 8);
    uint64_t v0 = k0 ^ 0x736f6d6570736575ULL;
    uint64_t v1 = k1 ^ 0x646f72616e646f6dULL;
    uint64_t v2 = k0 ^ 0x6c7967656e657261ULL;
    uint64_t v3 = k1 ^ 0x7465646279746573ULL;

    const size_t full = len & ~(size_t)7;
    for (size_t i = 0; i < full; i += 8)
    {
        const uint64_t m = load64le(data + i);
        v3 ^= m;
        sipRound(v0, v1, v2, v3);
        sipRound(v0, v1, v2, v3);
        v0 ^= m;
    }
    uint64_t b = (uint64_t)(len & 0xff) << 56;
    for (size_t i = full; i < len; i++)
        b |= (uint64_t)data[i] << (8 * (i - full));
    v3 ^= b;
    sipRound(v0, v1, v2, v3);
    sipRound(v0, v1, v2, v3);
    v0 ^= b;
    v2 ^= 0xff;
    for (int i = 0; i < 4; i++)
        sipRound(v0, v1, v2, v3);
    return v0 ^ v1 ^ v2 ^ v3;
}

// ------------------------------------------------------------ signing packets

class Signer
{
public:
    void begin(const uint8_t uid[6])
    {
        static const uint8_t label[10] = {'e', 's', 'p', 'n', 'o', 'w', 'l', 'n', 'k', '1'};
        memcpy(key, uid, 6);
        memcpy(key + 6, label, sizeof(label));
    }

    // The tag is always the last 8 bytes of the packet
    void sign(uint8_t *packet, size_t len) const
    {
        const uint64_t tag = sipHash24(key, packet, len - 8);
        for (int i = 0; i < 8; i++)
            packet[len - 8 + i] = (uint8_t)(tag >> (8 * i));
    }

    bool verify(const uint8_t *packet, size_t len) const
    {
        const uint64_t tag = sipHash24(key, packet, len - 8);
        uint8_t diff = 0;
        for (int i = 0; i < 8; i++)
            diff |= packet[len - 8 + i] ^ (uint8_t)(tag >> (8 * i));
        return diff == 0;
    }

private:
    uint8_t key[16] = {0};
};

inline bool headerIs(const uint8_t *data, size_t len, PacketType type, size_t expectedLen)
{
    return len == expectedLen && data[0] == PROTO_MAGIC0 && data[1] == PROTO_MAGIC1
        && data[2] == PROTO_VERSION && data[3] == type;
}

inline void fillHeader(PacketHeader &h, PacketType type)
{
    h.magic0 = PROTO_MAGIC0;
    h.magic1 = PROTO_MAGIC1;
    h.version = PROTO_VERSION;
    h.type = type;
}

// Copy into a fixed-size, zero-padded, not necessarily terminated field
inline void packText(char *dst, size_t size, const char *src)
{
    memset(dst, 0, size);
    for (size_t i = 0; i < size && src && src[i]; i++)
        dst[i] = src[i];
}

// Copy out of such a field into a terminated string, dst must hold size + 1.
// ';' is a separator in the handset menu, and non printable characters would draw garbage.
inline void unpackText(char *dst, const char *src, size_t size)
{
    size_t i = 0;
    for (; i < size && src[i]; i++)
        dst[i] = (src[i] >= ' ' && src[i] <= '~' && src[i] != ';') ? src[i] : '?';
    dst[i] = 0;
}

} // namespace espnowlink
