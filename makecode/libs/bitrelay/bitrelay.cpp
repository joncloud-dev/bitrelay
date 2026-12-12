#include "pxt.h"
#include "jc.h"

namespace bitrelay {

#if MICROBIT_CODAL

#define PENDING 8
#define CMDS 8

static jc_ctx ctx;
static bool ready;
static struct {
    uint8_t piv[JC_PIV_MAX];
    uint8_t len;
} pending[PENDING];
static int pendingNext;

static jc_command cmds[CMDS];
static int cmdCount;
static uint32_t appliedVersion;
static bool ackPending;
static uint32_t ackVersion;
static uint8_t ackDiff[JC_DOWNLINK_MAX];
static size_t ackDiffLen;

/** Remembers the PIV for matching the 'K' reply; adds the 4 bytes sendRawPacket drops. */
static Buffer sendable(const uint8_t *frame, size_t flen, const uint8_t *piv, size_t pivLen) {
    memcpy(pending[pendingNext].piv, piv, pivLen);
    pending[pendingNext].len = pivLen;
    pendingNext = (pendingNext + 1) % PENDING;

    Buffer out = mkBuffer(NULL, flen + 4);
    memcpy(out->data, frame, flen);
    return out;
}

/** Keeps a verified envelope's shadow delta; a version seen before is only re-acked. */
static void takeDelta(const uint8_t *env, size_t len) {
    const uint8_t *diff;
    size_t diffLen;
    uint32_t version;
    int n;

    cmdCount = 0;
    if (jc_envelope_commands(env, len, &version, &diff, &diffLen, cmds, CMDS, &n) != 1)
        return;
    if (version > appliedVersion) {
        appliedVersion = version;
        cmdCount = n;
    }
    ackVersion = version;
    memcpy(ackDiff, diff, diffLen);
    ackDiffLen = diffLen;
    ackPending = true;
}

static uint32_t nextGeneration() {
    uint32_t gen = 0;
    KeyValuePair *kv = uBit.storage.get("jcgen");
    if (kv) {
        memcpy(&gen, kv->value, sizeof(gen));
        delete kv;
    }
    gen++;
    uBit.storage.put("jcgen", (uint8_t *)&gen, sizeof(gen));
    return gen;
}

//%
bool _init(String classCode) {
    char code[JC_CLASS_CODE_MAX + 1];
    jc_class_keys keys;
    int n = classCode->getUTF8Size();

    if (n <= 0 || n > JC_CLASS_CODE_MAX)
        return false;
    memcpy(code, classCode->getUTF8Data(), n);
    code[n] = 0;
    if (jc_class_decode(code, &keys) != 0)
        return false;
    ready = jc_ctx_init(&ctx, &keys, microbit_serial_number(), nextGeneration()) == 0;
    memset(&keys, 0, sizeof(keys));
    return ready;
}

/** Returns the 'J' frame plus 4 trailing bytes that radio.sendRawPacket drops. */
//%
Buffer _uplink(String name, TNumber value) {
    uint8_t telem[48];
    uint8_t frame[JC_FRAME_MAX];
    uint8_t piv[JC_PIV_MAX];
    size_t tlen, flen, pivLen;
    char key[16];
    int n = name->getUTF8Size();

    if (!ready || n <= 0 || n >= (int)sizeof(key))
        return mkBuffer(NULL, 0);
    memcpy(key, name->getUTF8Data(), n);
    key[n] = 0;
    tlen = jc_cbor_metric_float(key, toDouble(value), telem, sizeof(telem));
    if (tlen == 0 ||
        jc_uplink_frame(&ctx, telem, tlen, frame, sizeof(frame), &flen, piv, &pivLen) != 0)
        return mkBuffer(NULL, 0);
    return sendable(frame, flen, piv, pivLen);
}

/**
 * Returns the POST /s frame acknowledging the last delta (reporting its values
 * back, or only its version when they do not fit), or an empty buffer.
 */
//%
Buffer _ack() {
    uint8_t body[JC_DOWNLINK_MAX + 8];
    uint8_t frame[JC_FRAME_MAX];
    uint8_t piv[JC_PIV_MAX];
    size_t blen, flen, pivLen;

    if (!ready || !ackPending)
        return mkBuffer(NULL, 0);
    ackPending = false;
    blen = jc_cbor_shadow_ack(ackVersion, ackDiff, ackDiffLen, body, sizeof(body));
    if (blen == 0 ||
        jc_request_frame(&ctx, 's', body, blen, frame, sizeof(frame), &flen, piv, &pivLen) != 0) {
        blen = jc_cbor_shadow_ack(ackVersion, NULL, 0, body, sizeof(body));
        if (blen == 0 ||
            jc_request_frame(&ctx, 's', body, blen, frame, sizeof(frame), &flen, piv, &pivLen) != 0)
            return mkBuffer(NULL, 0);
    }
    return sendable(frame, flen, piv, pivLen);
}

/** Number of commands from the last verified delta. */
//%
int _commandCount() {
    return cmdCount;
}

/** Name of command i. */
//%
String _commandName(int i) {
    return mkString(i >= 0 && i < cmdCount ? cmds[i].name : "", -1);
}

/** True if command i carries text rather than a number. */
//%
bool _commandIsText(int i) {
    return i >= 0 && i < cmdCount && cmds[i].is_text;
}

/** Number value of command i (true/false as 1/0). */
//%
TNumber _commandNumber(int i) {
    return fromDouble(i >= 0 && i < cmdCount ? cmds[i].number : 0);
}

/** Text value of command i. */
//%
String _commandText(int i) {
    return mkString(i >= 0 && i < cmdCount ? cmds[i].text : "", -1);
}

/**
 * Verifies a buffer from radio.readRawPacket: the frame zero-padded to the radio
 * packet size, then 4 RSSI bytes. The frame length is not reported, so try each
 * length from the zero-trimmed one up to the padded size.
 */
//%
bool _downlink(Buffer raw) {
    uint8_t payload[JC_DOWNLINK_MAX];
    size_t outLen;

    if (!ready || raw->length < 4 + 6 || raw->data[0] != 'K')
        return false;
    size_t maxLen = raw->length - 4;
    size_t minLen = maxLen;
    while (minLen > 0 && raw->data[minLen - 1] == 0)
        minLen--;
    for (size_t flen = minLen; flen <= maxLen; flen++) {
        for (int i = 0; i < PENDING; i++) {
            if (pending[i].len == 0)
                continue;
            if (jc_downlink_frame(&ctx, raw->data, flen, pending[i].piv, pending[i].len,
                                  payload, sizeof(payload), &outLen) == 0) {
                pending[i].len = 0;
                takeDelta(payload, outLen);
                return true;
            }
        }
    }
    return false;
}

/*
 * USB bridge: exact-length radio datagrams. radio.readRawPacket zero-pads to the
 * maximum packet size and drops the length, but the server needs the exact 'J'
 * frame (its ciphertext has no length field), so the bridge reads CODAL directly.
 */
static int bridgeLastRssi;

/** Next queued datagram with its exact length, or an empty buffer. */
//%
Buffer _bridgeRead() {
    PacketBuffer p = uBit.radio.datagram.recv();
    if (p == PacketBuffer::EmptyPacket || p.length() <= 0)
        return mkBuffer(NULL, 0);
    bridgeLastRssi = p.getRSSI();
    return mkBuffer(p.getBytes(), p.length());
}

/** RSSI (dBm) of the datagram last returned by _bridgeRead. */
//%
int _bridgeRssi() {
    return bridgeLastRssi;
}

/** Transmits buf as one datagram, byte for byte (at most JC_FRAME_MAX bytes). */
//%
void _bridgeSend(Buffer buf) {
    if (buf->length > 0 && buf->length <= JC_FRAME_MAX)
        uBit.radio.datagram.send(buf->data, buf->length);
}

#else

//%
bool _init(String classCode) {
    return false;
}

//%
Buffer _uplink(String name, TNumber value) {
    return mkBuffer(NULL, 0);
}

//%
bool _downlink(Buffer raw) {
    return false;
}

//%
Buffer _ack() {
    return mkBuffer(NULL, 0);
}

/** Number of commands from the last verified delta. */
//%
int _commandCount() {
    return 0;
}

/** Name of command i. */
//%
String _commandName(int i) {
    return mkString("", -1);
}

/** True if command i carries text rather than a number. */
//%
bool _commandIsText(int i) {
    return false;
}

/** Number value of command i (true/false as 1/0). */
//%
TNumber _commandNumber(int i) {
    return fromDouble(0);
}

/** Text value of command i. */
//%
String _commandText(int i) {
    return mkString("", -1);
}

//%
Buffer _bridgeRead() {
    return mkBuffer(NULL, 0);
}

//%
int _bridgeRssi() {
    return 0;
}

//%
void _bridgeSend(Buffer buf) {
}

#endif

} // namespace bitrelay
