/*
 * aawppd - WPP (WiFi Projection Protocol) bypass daemon for CMU 74.00.324.
 *
 * Plays the head-unit side of the Android Auto wireless bootstrap on the
 * BCA-provided RFCOMM pts (service 14 "Android VDT"). Sequence:
 *   HU -> WifiVersionRequest(4)      phone -> WifiVersionResponse(5)
 *   HU -> WifiStartRequest(1) ip:port
 *   phone -> WifiInfoRequest(2)      HU -> WifiInfoResponse(3) creds
 *   phone joins AP, opens TCP, phone -> WifiStartResponse(7)
 * Frame: [u16be payload_len][u16be msg_id][payload]
 *
 * Usage: aawppd <pts> <ssid> <key> <bssid> <ip> <port> [-f freqMHz]
 * Static build for glibc 2.11 CMU.
 */
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>
#include <time.h>
#include <unistd.h>

#define LOGF(...) do { fprintf(stderr, __VA_ARGS__); fflush(stderr); } while (0)

static void evarint(uint64_t v, uint8_t **o) {
    while (v >= 0x80) { *(*o)++ = (v & 0x7f) | 0x80; v >>= 7; }
    *(*o)++ = v;
}
static void efield_varint(uint32_t f, uint64_t v, uint8_t **o) {
    evarint((f << 3) | 0, o); evarint(v, o);
}
static void efield_str(uint32_t f, const char *s, uint8_t **o) {
    evarint((f << 3) | 2, o);
    evarint(strlen(s), o);
    memcpy(*o, s, strlen(s)); *o += strlen(s);
}

static int read_full(int fd, uint8_t *buf, size_t len, int timeout_ms) {
    size_t got = 0;
    while (got < len) {
        fd_set rf; FD_ZERO(&rf); FD_SET(fd, &rf);
        struct timeval tv = { timeout_ms / 1000, (timeout_ms % 1000) * 1000 };
        int s = select(fd + 1, &rf, 0, 0, &tv);
        if (s <= 0) return s == 0 ? -2 : -1;
        ssize_t n = read(fd, buf + got, len - got);
        if (n <= 0) return -1;
        got += n;
    }
    return 0;
}

static int send_frame(int fd, uint16_t id, const uint8_t *pl, uint16_t len) {
    uint8_t h[4] = { len >> 8, len, id >> 8, id & 0xff };
    if (write(fd, h, 4) != 4) return -1;
    if (len && write(fd, pl, len) != len) return -1;
    LOGF(">> id=%u len=%u\n", id, len);
    return 0;
}

static int read_frame(int fd, uint16_t *id, uint8_t *pl, uint16_t *len,
                      int timeout_ms) {
    uint8_t h[4];
    int r = read_full(fd, h, 4, timeout_ms);
    if (r) return r;
    *len = (h[0] << 8) | h[1];
    *id = (h[2] << 8) | h[3];
    if (*len > 4096) return -3;
    if (*len) {
        r = read_full(fd, pl, *len, timeout_ms);
        if (r) return r;
    }
    LOGF("<< id=%u len=%u: ", *id, *len);
    for (int i = 0; i < *len && i < 48; i++) LOGF("%02x", pl[i]);
    LOGF("\n");
    return 0;
}

int main(int argc, char **argv) {
    if (argc < 7) {
        fprintf(stderr, "usage: %s <pts> <ssid> <key> <bssid> <ip> <port> [-f freq]\n", argv[0]);
        return 2;
    }
    const char *pts = argv[1], *ssid = argv[2], *key = argv[3],
               *bssid = argv[4], *ip = argv[5];
    int port = atoi(argv[6]);
    int freq = 2437; /* channel 6 default; 2.4GHz only on WL1271 */
    for (int i = 7; i + 1 < argc; i++)
        if (!strcmp(argv[i], "-f")) freq = atoi(argv[i + 1]);

    int fd = open(pts, O_RDWR | O_NOCTTY);
    if (fd < 0) { perror("open pts"); return 3; }
    LOGF("aawppd: opened %s\n", pts);

    uint8_t pl[4096], *o;

    /* 1) WifiVersionRequest (id=4): major=1 minor=6, one channel (MHz) */
    o = pl;
    efield_varint(1, 1, &o);       /* major */
    efield_varint(2, 6, &o);       /* minor */
    efield_varint(3, freq, &o);    /* supported_wifi_channels */
    if (send_frame(fd, 4, pl, o - pl)) goto fail;

    /* expect WifiVersionResponse (id=5) */
    {
        uint16_t id, len;
        int r = read_frame(fd, &id, pl, &len, 8000);
        if (r) { LOGF("no version response (%d)\n", r); goto fail; }
        if (id != 5) LOGF("warn: expected id=5 got %u\n", id);
    }

    /* 2) WifiStartRequest (id=1): ip_address, port */
    o = pl;
    efield_str(1, ip, &o);
    efield_varint(2, port, &o);
    if (send_frame(fd, 1, pl, o - pl)) goto fail;

    /* 3) expect WifiInfoRequest (id=2) -> send WifiInfoResponse (id=3) */
    for (int tries = 0; tries < 3; tries++) {
        uint16_t id, len;
        int r = read_frame(fd, &id, pl, &len, 10000);
        if (r) { LOGF("no info request (%d)\n", r); goto fail; }
        if (id == 8) { /* WifiPingRequest -> pong */
            send_frame(fd, 9, pl, len);
            tries--; continue;
        }
        if (id != 2) { LOGF("warn: expected id=2 got %u\n", id); continue; }

        o = pl;
        efield_str(1, ssid, &o);
        efield_str(2, key, &o);
        efield_str(3, bssid, &o);
        efield_varint(4, 8, &o);   /* WPA2_PERSONAL */
        efield_varint(5, 0, &o);   /* STATIC */
        if (send_frame(fd, 3, pl, o - pl)) goto fail;
        break;
    }

    /* 4) wait for WifiStartResponse (id=7) — phone connected via TCP */
    for (int tries = 0; tries < 6; tries++) {
        uint16_t id, len;
        int r = read_frame(fd, &id, pl, &len, 15000);
        if (r == -2) { LOGF("timeout waiting start response\n"); break; }
        if (r) break;
        if (id == 8) { send_frame(fd, 9, pl, len); tries--; continue; }
        if (id == 7) { LOGF("WifiStartResponse received - DONE\n"); break; }
    }

    LOGF("aawppd: bootstrap finished\n");
    close(fd);
    return 0;
fail:
    LOGF("aawppd: failed\n");
    close(fd);
    return 4;
}
