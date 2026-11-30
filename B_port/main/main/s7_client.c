/*
 * Minimal S7comm client for Siemens S7-200 SMART (ISO-on-TCP, TCP port 102).
 * Byte layout cross-checked against python-snap7 3.4 (pure python impl).
 */
#include "s7_client.h"

#include <string.h>
#include <errno.h>
#include "esp_log.h"
#include "lwip/sockets.h"
#include "esp_rom_sys.h"

static const char *TAG = "s7";

/* ---- TPKT/COTP framing helpers ---- */

static int s7_send_all(int sock, const uint8_t *buf, size_t len)
{
    size_t off = 0;
    while (off < len) {
        int n = send(sock, buf + off, len - off, 0);
        if (n <= 0) {
            return -1;
        }
        off += n;
    }
    return 0;
}

/* read exactly n bytes */
static int s7_recv_all(int sock, uint8_t *buf, size_t len)
{
    size_t off = 0;
    while (off < len) {
        int n = recv(sock, buf + off, len - off, 0);
        if (n <= 0) {
            return -1;
        }
        off += n;
    }
    return 0;
}

/* receive one TPKT frame; returns payload length (after 4-byte TPKT header),
 * payload written to out (cap bytes). -1 on error. */
static int s7_recv_tpkt(int sock, uint8_t *out, size_t cap)
{
    uint8_t hdr[4];
    if (s7_recv_all(sock, hdr, 4) != 0) {
        return -1;
    }
    if (hdr[0] != 3) {
        ESP_LOGE(TAG, "bad TPKT version 0x%02x", hdr[0]);
        return -1;
    }
    size_t total = ((size_t)hdr[2] << 8) | hdr[3];
    if (total < 4 || total - 4 > cap) {
        ESP_LOGE(TAG, "bad TPKT length %u", (unsigned)total);
        return -1;
    }
    if (s7_recv_all(sock, out, total - 4) != 0) {
        return -1;
    }
    return (int)(total - 4);
}

/* send a COTP DT payload wrapped in TPKT */
static int s7_send_pdu(int sock, const uint8_t *pdu, size_t len)
{
    uint8_t hdr[7] = {
        0x03, 0x00,
        (uint8_t)((len + 7) >> 8), (uint8_t)(len + 7),
        0x02, 0xf0, 0x80,           /* COTP DT */
    };
    if (s7_send_all(sock, hdr, 7) != 0) {
        return -1;
    }
    return s7_send_all(sock, pdu, len);
}

/* ---- public API ---- */

void s7_disconnect(s7_client_t *c)
{
    if (c->sock >= 0) {
        close(c->sock);
        c->sock = -1;
    }
}

esp_err_t s7_connect(s7_client_t *c, const char *ip, uint16_t port)
{
    memset(c, 0, sizeof(*c));
    c->sock = -1;

    struct sockaddr_in dst = {
        .sin_family = AF_INET,
        .sin_port = htons(port),
    };
    inet_aton(ip, &dst.sin_addr);

    int s = socket(AF_INET, SOCK_STREAM, 0);
    if (s < 0) {
        return ESP_FAIL;
    }
    struct timeval tv = { .tv_sec = 3, .tv_usec = 0 };
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));

    if (connect(s, (struct sockaddr *)&dst, sizeof(dst)) != 0) {
        ESP_LOGW(TAG, "TCP connect failed errno=%d", errno);
        close(s);
        return ESP_FAIL;
    }

    /* COTP Connection Request:
     * calling TSAP 0x0100, called TSAP 0x0101 (PG, rack0/slot1 — what
     * python-snap7 derives for S7-200 SMART), TPDU size 1024 */
    static const uint8_t cr[] = {
        0x03, 0x00, 0x00, 0x16,       /* TPKT */
        0x11, 0xe0,                   /* COTP CR, length 17 */
        0x00, 0x00, 0x00, 0x01, 0x00, /* dst-ref, src-ref, class 0 */
        0xc1, 0x02, 0x01, 0x00,       /* calling TSAP 0x0100 */
        0xc2, 0x02, 0x01, 0x01,       /* called TSAP  0x0101 */
        0xc0, 0x01, 0x0a,             /* TPDU size 1024 */
    };
    if (s7_send_all(s, cr, sizeof(cr)) != 0) {
        close(s);
        return ESP_FAIL;
    }
    uint8_t buf[128];
    int n = s7_recv_tpkt(s, buf, sizeof(buf));
    if (n < 2 || buf[1] != 0xd0) {
        ESP_LOGE(TAG, "COTP CC missing (got 0x%02x)", n >= 2 ? buf[1] : 0);
        close(s);
        return ESP_FAIL;
    }

    c->sock = s;

    /* S7 setup communication: negotiate PDU 480 (AMQ 1/1 like python-snap7) */
    c->seq++;
    uint8_t setup[] = {
        0x32, 0x01, 0x00, 0x00,
        (uint8_t)(c->seq >> 8), (uint8_t)c->seq,
        0x00, 0x08, 0x00, 0x00,       /* param len 8, data len 0 */
        0xf0, 0x00, 0x00, 0x01, 0x00, 0x01, 0x01, 0xe0, /* setup: AMQ 1/1, PDU 480 */
    };
    if (s7_send_pdu(c->sock, setup, sizeof(setup)) != 0) {
        s7_disconnect(c);
        return ESP_FAIL;
    }
    uint8_t rbuf[64];
    int rn = s7_recv_tpkt(c->sock, rbuf, sizeof(rbuf));
    if (rn < 3 + 12 || rbuf[0] != 0x02 || rbuf[1] != 0xf0 || rbuf[2] != 0x80 || rbuf[3 + 1] != 0x03) {
        ESP_LOGE(TAG, "S7 setup ack missing, rn=%d bytes:", rn);
        for (int i = 0; i < rn && i < 32; i++) {
            esp_rom_printf("%02x ", rbuf[i]);
        }
        esp_rom_printf("\n");
        s7_disconnect(c);
        return ESP_FAIL;
    }
    /* setup ack: S7 hdr(12) + params(func,0,res,amq,amq,pdu16) -> pdu at 18..19 */
    if (rn >= 3 + 20) {
        c->pdu_len = ((uint16_t)rbuf[3 + 18] << 8) | rbuf[3 + 19];
    } else {
        c->pdu_len = 480;
    }
    ESP_LOGI(TAG, "S7 connected, negotiated PDU=%u", c->pdu_len);
    return ESP_OK;
}

/* build a read/write request; returns pdu length */
static size_t build_rw(uint8_t *pdu, s7_client_t *c, bool write,
                       uint8_t area, uint16_t db, uint16_t start,
                       const uint8_t *data, uint16_t len)
{
    c->seq++;
    uint32_t addr_bits = (uint32_t)start * 8;

    pdu[0] = 0x32;                       /* protocol id */
    pdu[1] = 0x01;                       /* job */
    pdu[2] = 0x00; pdu[3] = 0x00;        /* reserved */
    pdu[4] = (uint8_t)(c->seq >> 8);
    pdu[5] = (uint8_t)c->seq;

    if (!write) {
        pdu[6] = 0x00; pdu[7] = 0x0e;    /* param len 14 */
        pdu[8] = 0x00; pdu[9] = 0x00;    /* data len 0 */
        pdu[10] = 0x04;                  /* read */
        pdu[11] = 0x01;                  /* item count */
        pdu[12] = 0x12; pdu[13] = 0x0a;  /* var spec, len 10 */
        pdu[14] = 0x10;                  /* syntax S7-Any */
        pdu[15] = 0x02;                  /* transport BYTE */
        pdu[16] = (uint8_t)(len >> 8); pdu[17] = (uint8_t)len;
        pdu[18] = (uint8_t)(db >> 8); pdu[19] = (uint8_t)db;
        pdu[20] = area;
        pdu[21] = (uint8_t)(addr_bits >> 16);
        pdu[22] = (uint8_t)(addr_bits >> 8);
        pdu[23] = (uint8_t)(addr_bits);
        return 24;
    } else {
        uint16_t plen = 14;
        uint16_t dlen = 4 + len;
        pdu[6] = (uint8_t)(plen >> 8); pdu[7] = (uint8_t)plen;
        pdu[8] = (uint8_t)(dlen >> 8); pdu[9] = (uint8_t)dlen;
        pdu[10] = 0x05;                  /* write */
        pdu[11] = 0x01;
        pdu[12] = 0x12; pdu[13] = 0x0a;
        pdu[14] = 0x10;
        pdu[15] = 0x02;
        pdu[16] = (uint8_t)(len >> 8); pdu[17] = (uint8_t)len;
        pdu[18] = (uint8_t)(db >> 8); pdu[19] = (uint8_t)db;
        pdu[20] = area;
        pdu[21] = (uint8_t)(addr_bits >> 16);
        pdu[22] = (uint8_t)(addr_bits >> 8);
        pdu[23] = (uint8_t)(addr_bits);
        /* data section: return code, transport 0x04, length IN BITS (x8, as python-snap7 does) */
        pdu[24] = 0x00;
        pdu[25] = 0x04;
        pdu[26] = (uint8_t)(((uint16_t)len * 8) >> 8); pdu[27] = (uint8_t)((uint16_t)len * 8);
        memcpy(pdu + 28, data, len);
        return 28 + len;
    }
}

/* strip TPKT/COTP, validate S7 header; returns pointer offset of S7 PDU in buf */
static int s7_xchg(s7_client_t *c, uint8_t *pdu, size_t pdu_len, uint8_t *rbuf, size_t cap)
{
    if (s7_send_pdu(c->sock, pdu, pdu_len) != 0) {
        return -1;
    }
    int n = s7_recv_tpkt(c->sock, rbuf, cap);
    if (n < 3 + 12) {
        return -1;
    }
    if (rbuf[0] != 0x02 || rbuf[1] != 0xf0) {
        return -1;
    }
    const uint8_t *s7 = rbuf + 3;
    if (s7[0] != 0x32 || s7[1] != 0x03) {  /* ack-data */
        ESP_LOGE(TAG, "S7 hdr error %02x %02x", s7[0], s7[1]);
        return -1;
    }
    if (s7[10] != 0x00 || s7[11] != 0x00) { /* error code */
        ESP_LOGE(TAG, "S7 error code %02x %02x", s7[10], s7[11]);
        return -1;
    }
    return 3; /* S7 PDU starts here */
}

esp_err_t s7_read(s7_client_t *c, uint8_t area, uint16_t db, uint16_t start,
                  uint16_t len, uint8_t *out)
{
    uint8_t pdu[32];
    uint8_t rbuf[560];
    size_t pl = build_rw(pdu, c, false, area, db, start, NULL, len);
    int off = s7_xchg(c, pdu, pl, rbuf, sizeof(rbuf));
    if (off < 0) {
        return ESP_FAIL;
    }
    const uint8_t *s7 = rbuf + off;
    uint16_t param_len = ((uint16_t)s7[6] << 8) | s7[7];
    /* params: func(04) count(01) ; then data head: ret, ts, len16 */
    const uint8_t *p = s7 + 12;
    if (param_len < 2 || p[0] != 0x04) {
        return ESP_FAIL;
    }
    const uint8_t *d = p + param_len;
    if (d[0] != 0xff) {  /* item return code 0xff = success */
        ESP_LOGW(TAG, "read item ret=0x%02x", d[0]);
        return ESP_FAIL;
    }
    uint16_t dlen = ((uint16_t)d[2] << 8) | d[3];
    if (dlen < len) {
        return ESP_FAIL;
    }
    memcpy(out, d + 4, len);
    return ESP_OK;
}

esp_err_t s7_write(s7_client_t *c, uint8_t area, uint16_t db, uint16_t start,
                   const uint8_t *in, uint16_t len)
{
    uint8_t pdu[560];
    uint8_t rbuf[128];
    size_t pl = build_rw(pdu, c, true, area, db, start, in, len);
    int off = s7_xchg(c, pdu, pl, rbuf, sizeof(rbuf));
    if (off < 0) {
        return ESP_FAIL;
    }
    const uint8_t *s7 = rbuf + off;
    uint16_t param_len = ((uint16_t)s7[6] << 8) | s7[7];
    const uint8_t *p = s7 + 12;
    const uint8_t *d = p + param_len;
    if (d[0] != 0xff) {  /* write success code */
        ESP_LOGW(TAG, "write item ret=0x%02x", d[0]);
        return ESP_FAIL;
    }
    return ESP_OK;
}
