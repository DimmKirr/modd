// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Dmitry Kireev (@DimmKirr)

/* Clean-room async HTTP/1.1 GET client on lwIP raw TCP API.
 * Single concurrent request, callback-based, no malloc. */

#ifdef CONFIG_LWIP

#include "lwip/tcp.h"
#include "lwip/dns.h"

/* ---- callback type ---------------------------------------------------- */

typedef void (*http_done_cb)(int status, const uint8_t *body,
                             uint32_t body_len, void *ctx);

/* ---- state machine ---------------------------------------------------- */

#define HTTP_IDLE          0
#define HTTP_DNS_WAIT      1
#define HTTP_CONNECTING    2
#define HTTP_TLS_HANDSHAKE 3
#define HTTP_RECV_HEADERS  4
#define HTTP_RECV_BODY     5
#define HTTP_DONE          6
#define HTTP_ERROR         7

#define HTTP_BUF_SIZE      2048
#define HTTP_TIMEOUT_MS    30000
#define HTTP_DL_TIMEOUT_MS 120000
#define HTTP_DL_RING_SIZE  4096

#define HTTP_METHOD_GET  0
#define HTTP_METHOD_POST 1

static struct {
    uint8_t        state;
    struct tcp_pcb *pcb;
    http_done_cb   cb;
    void          *ctx;
    ip_addr_t      server_ip;
    char           host[64];
    char           path[192];
    uint8_t        buf[HTTP_BUF_SIZE];
    uint32_t       buf_len;
    uint32_t       body_offset;  /* offset of body within buf */
    int            status_code;
    uint32_t       content_length;
    uint8_t        have_content_length;
    uint8_t        have_chunked; /* Transfer-Encoding: chunked (packs into CL padding) */
    uint32_t       start_ms;
    FIL           *dl_fp;        /* when set, body is streamed to this file */
    uint32_t       dl_written;   /* bytes written to dl_fp so far */
    uint16_t       port;         /* TCP port (default 80) */
    /* Deferred-write ring: TCP callbacks push here, http_poll drains to FatFs.
       Keeps synchronous SCSI WRITE10 out of lwIP context so the USB bulk
       endpoint shared with ECM is not corrupted. */
    uint8_t        dl_ring[HTTP_DL_RING_SIZE];
    volatile uint32_t dl_ring_wr;
    volatile uint32_t dl_ring_rd;
    uint8_t        dl_done;      /* server closed or content-length reached */
    uint8_t        dl_disarm_ecm; /* set before SCSI write, checked by ecm_rx_poll */
    uint8_t        use_tls;      /* set when port is 443 or caller requests TLS */
    uint8_t        method;       /* HTTP_METHOD_GET or HTTP_METHOD_POST */
    const uint8_t *req_body;     /* POST body (caller's buffer, not copied) */
    uint32_t       req_body_len;
    const char    *auth;         /* Authorization header value or NULL */
} http_state __attribute__((section(".pool_net")));

/* ---- forward declarations --------------------------------------------- */

static err_t http_connected_cb(void *arg, struct tcp_pcb *tpcb, err_t err);
static err_t http_recv_cb(void *arg, struct tcp_pcb *tpcb, struct pbuf *p, err_t err);
static void  http_err_cb(void *arg, err_t err);
static void  http_finish(int status);
static void  http_send_request(struct tcp_pcb *tpcb);
static uint32_t http_dl_ring_avail(void);
static void     http_dl_ring_push(const uint8_t *data, uint32_t len);
static uint32_t http_find_body(const uint8_t *data, uint32_t len);
static int      http_parse_status(const uint8_t *data, uint32_t len);
static uint32_t http_parse_content_length(const uint8_t *hdr, uint32_t hdr_len,
                                          uint8_t *found);
static uint8_t  http_parse_chunked(const uint8_t *hdr, uint32_t hdr_len);
static uint32_t http_decode_chunked(uint8_t *body, uint32_t body_len);

/* ---- TLS integration -------------------------------------------------- */

#ifdef CONFIG_TLS
static void http_tls_ready(void *arg)
{
    (void)arg;
    if (http_state.state != HTTP_TLS_HANDSHAKE)
        return;
    modd_log("http: tls ready, sending request");
    http_send_request(http_state.pcb);
}

static void http_tls_data(const uint8_t *data, uint32_t len, void *arg)
{
    (void)arg;

    /* TLS EOF: clean close signals end of response */
    if (!data && len == 0) {
        if (http_state.state == HTTP_RECV_BODY) {
            int code = http_state.status_code > 0 ? http_state.status_code : -1;
            http_finish(code);
        }
        return;
    }

    /* feed decrypted data into the HTTP parser — reuse the same logic
       as http_recv_cb but without the pbuf layer */
    if (http_state.dl_fp && http_state.state == HTTP_RECV_BODY) {
        uint32_t avail = http_dl_ring_avail();
        if (len > avail) len = avail;
        if (len > 0)
            http_dl_ring_push(data, len);
        if (http_state.have_content_length) {
            uint32_t total_in = http_state.dl_written +
                ((http_state.dl_ring_wr + HTTP_DL_RING_SIZE - http_state.dl_ring_rd)
                 % HTTP_DL_RING_SIZE);
            if (total_in >= http_state.content_length)
                http_state.dl_done = 1;
        }
        return;
    }

    /* buffer mode: append to buf */
    uint32_t space = HTTP_BUF_SIZE - http_state.buf_len;
    uint32_t chunk = len > space ? space : len;
    if (chunk > 0) {
        memcpy(http_state.buf + http_state.buf_len, data, chunk);
        http_state.buf_len += chunk;
    }

    if (http_state.state == HTTP_RECV_HEADERS) {
        uint32_t body_off = http_find_body(http_state.buf, http_state.buf_len);
        if (body_off > 0) {
            http_state.body_offset = body_off;
            http_state.status_code = http_parse_status(http_state.buf, body_off);
            http_state.content_length = http_parse_content_length(
                http_state.buf, body_off, &http_state.have_content_length);
            http_state.have_chunked = http_parse_chunked(
                http_state.buf, body_off);
            http_state.state = HTTP_RECV_BODY;
            modd_log_int("http: status=", (int32_t)http_state.status_code);
            if (http_state.dl_fp && http_state.buf_len > body_off) {
                uint32_t init_body = http_state.buf_len - body_off;
                uint32_t avail = http_dl_ring_avail();
                if (init_body > avail) init_body = avail;
                if (init_body > 0)
                    http_dl_ring_push(http_state.buf + body_off, init_body);
            }
        }
    }

    if (http_state.state == HTTP_RECV_BODY && !http_state.dl_fp) {
        if (http_state.have_content_length) {
            uint32_t body_len = http_state.buf_len - http_state.body_offset;
            if (body_len >= http_state.content_length)
                http_finish(http_state.status_code);
        }
    }
}

static void http_tls_error(void *arg)
{
    (void)arg;
    modd_log("http: tls error");
    http_finish(-1);
}
#endif /* CONFIG_TLS */

/* ---- deferred-write ring ---------------------------------------------- */

static uint32_t http_dl_ring_avail(void)
{
    uint32_t wr = http_state.dl_ring_wr;
    uint32_t rd = http_state.dl_ring_rd;
    return (rd + HTTP_DL_RING_SIZE - 1 - wr) % HTTP_DL_RING_SIZE;
}

static void http_dl_ring_push(const uint8_t *data, uint32_t len)
{
    uint32_t wr = http_state.dl_ring_wr;
    uint32_t i;
    for (i = 0; i < len; i++) {
        http_state.dl_ring[wr] = data[i];
        wr = (wr + 1) % HTTP_DL_RING_SIZE;
    }
    http_state.dl_ring_wr = wr;
}

static void http_dl_flush(void)
{
    uint32_t rd = http_state.dl_ring_rd;
    uint32_t wr = http_state.dl_ring_wr;
    if (rd == wr)
        return;
    if (!http_state.dl_fp)
        return;

    /* SCSI WRITE10 on USB_BULK_HOST_EP corrupts the ECM endpoint's DMA
       buffers and RXTYPE if ECM RX is armed on the same endpoint.
       Set a flag so ecm_rx_poll re-arms from a clean state afterwards. */
    http_state.dl_disarm_ecm = 1;

    if (wr > rd) {
        UINT bw;
        if (f_write(http_state.dl_fp, http_state.dl_ring + rd,
                    (UINT)(wr - rd), &bw) == FR_OK)
            http_state.dl_written += bw;
    } else {
        UINT bw;
        if (f_write(http_state.dl_fp, http_state.dl_ring + rd,
                    (UINT)(HTTP_DL_RING_SIZE - rd), &bw) == FR_OK)
            http_state.dl_written += bw;
        if (wr > 0) {
            if (f_write(http_state.dl_fp, http_state.dl_ring,
                        (UINT)wr, &bw) == FR_OK)
                http_state.dl_written += bw;
        }
    }
    http_state.dl_ring_rd = wr;
}

/* ---- internal helpers ------------------------------------------------- */

static void http_finish(int status)
{
    modd_log_int("http: done status=", (int32_t)status);
    /* flush any remaining ring data before calling back */
    if (http_state.dl_fp)
        http_dl_flush();
    if (http_state.have_chunked && !http_state.dl_fp &&
        http_state.body_offset > 0 &&
        http_state.buf_len > http_state.body_offset) {
        uint32_t raw_len = http_state.buf_len - http_state.body_offset;
        uint32_t decoded = http_decode_chunked(
            http_state.buf + http_state.body_offset, raw_len);
        http_state.buf_len = http_state.body_offset + decoded;
    }
    if (http_state.cb) {
        const uint8_t *body = 0;
        uint32_t body_len = 0;
        if (http_state.dl_fp) {
            body_len = http_state.dl_written;
        } else if (http_state.body_offset > 0 &&
                   http_state.buf_len > http_state.body_offset) {
            body = http_state.buf + http_state.body_offset;
            body_len = http_state.buf_len - http_state.body_offset;
        }
        http_state.cb(status, body, body_len, http_state.ctx);
    }
#ifdef CONFIG_TLS
    if (http_state.use_tls)
        tls_close();
#endif
    if (http_state.pcb) {
        tcp_arg(http_state.pcb, 0);
        tcp_recv(http_state.pcb, 0);
        tcp_err(http_state.pcb, 0);
        tcp_close(http_state.pcb);
        http_state.pcb = 0;
    }
    http_state.use_tls = 0;
    http_state.have_chunked = 0;
    http_state.port = 0;
    http_state.method = HTTP_METHOD_GET;
    http_state.req_body = 0;
    http_state.req_body_len = 0;
    http_state.auth = 0;
    http_state.state = HTTP_IDLE;
}

/* ---- parse HTTP status line from buffer ------------------------------- */

static int http_parse_status(const uint8_t *data, uint32_t len)
{
    /* "HTTP/1.x NNN ..." */
    uint32_t i = 0;
    int code = 0;

    /* skip to first space */
    while (i < len && data[i] != ' ') i++;
    if (i >= len) return -1;
    i++; /* skip space */

    /* parse 3-digit status */
    if (i + 3 > len) return -1;
    code = (data[i] - '0') * 100 + (data[i+1] - '0') * 10 + (data[i+2] - '0');
    return code;
}

/* ---- find \r\n\r\n header terminator --------------------------------- */

static uint32_t http_find_body(const uint8_t *data, uint32_t len)
{
    uint32_t i;
    if (len < 4) return 0;
    for (i = 0; i <= len - 4; i++) {
        if (data[i] == '\r' && data[i+1] == '\n' &&
            data[i+2] == '\r' && data[i+3] == '\n')
            return i + 4;
    }
    return 0;
}

/* ---- parse Content-Length from headers -------------------------------- */

static uint32_t http_parse_content_length(const uint8_t *hdr, uint32_t hdr_len,
                                          uint8_t *found)
{
    /* Scan for "Content-Length:" (case-insensitive enough for servers
     * that use standard capitalization). */
    const char *needle = "Content-Length:";
    uint32_t nlen = 15;
    uint32_t i, val;

    *found = 0;
    if (hdr_len < nlen) return 0;
    for (i = 0; i <= hdr_len - nlen; i++) {
        uint32_t j;
        uint8_t match = 1;
        for (j = 0; j < nlen; j++) {
            char a = (char)hdr[i + j];
            char b = needle[j];
            /* tolower for alpha chars */
            if (a >= 'A' && a <= 'Z') a += 32;
            if (b >= 'A' && b <= 'Z') b += 32;
            if (a != b) { match = 0; break; }
        }
        if (!match) continue;
        /* skip spaces after colon */
        j = i + nlen;
        while (j < hdr_len && hdr[j] == ' ') j++;
        /* parse digits */
        val = 0;
        while (j < hdr_len && hdr[j] >= '0' && hdr[j] <= '9') {
            val = val * 10 + (hdr[j] - '0');
            j++;
        }
        *found = 1;
        return val;
    }
    return 0;
}

/* ---- parse Transfer-Encoding: chunked -------------------------------- */

static uint8_t http_parse_chunked(const uint8_t *hdr, uint32_t hdr_len)
{
    const char *needle = "Transfer-Encoding:";
    uint32_t nlen = 18;
    uint32_t i;

    if (hdr_len < nlen + 7) return 0;
    for (i = 0; i <= hdr_len - nlen; i++) {
        uint32_t j;
        uint8_t match = 1;
        for (j = 0; j < nlen; j++) {
            char a = (char)hdr[i + j];
            char b = needle[j];
            if (a >= 'A' && a <= 'Z') a += 32;
            if (b >= 'A' && b <= 'Z') b += 32;
            if (a != b) { match = 0; break; }
        }
        if (!match) continue;
        j = i + nlen;
        while (j < hdr_len && hdr[j] == ' ') j++;
        if (j + 7 <= hdr_len) {
            const char *val = "chunked";
            uint8_t vmatch = 1;
            uint32_t k;
            for (k = 0; k < 7; k++) {
                char a = (char)hdr[j + k];
                if (a >= 'A' && a <= 'Z') a += 32;
                if (a != val[k]) { vmatch = 0; break; }
            }
            if (vmatch) return 1;
        }
    }
    return 0;
}

/* ---- decode chunked body in-place ------------------------------------ */

static uint32_t http_decode_chunked(uint8_t *body, uint32_t body_len)
{
    uint32_t src = 0, dst = 0;

    while (src < body_len) {
        uint32_t chunk_size = 0;
        uint8_t got_digit = 0;
        while (src < body_len) {
            uint8_t c = body[src];
            if (c >= '0' && c <= '9')      { chunk_size = chunk_size * 16 + (c - '0'); got_digit = 1; src++; }
            else if (c >= 'a' && c <= 'f') { chunk_size = chunk_size * 16 + (c - 'a' + 10); got_digit = 1; src++; }
            else if (c >= 'A' && c <= 'F') { chunk_size = chunk_size * 16 + (c - 'A' + 10); got_digit = 1; src++; }
            else break;
        }
        if (!got_digit) break;
        while (src < body_len && body[src] != '\n') src++;
        if (src < body_len) src++;

        if (chunk_size == 0) break;

        uint32_t to_copy = chunk_size;
        if (src + to_copy > body_len) to_copy = body_len - src;
        if (to_copy > 0) {
            uint32_t ci;
            for (ci = 0; ci < to_copy; ci++)
                body[dst + ci] = body[src + ci];
            dst += to_copy;
            src += to_copy;
        }
        if (src < body_len && body[src] == '\r') src++;
        if (src < body_len && body[src] == '\n') src++;
    }

    return dst;
}

/* ---- DNS callback ----------------------------------------------------- */

static void http_dns_cb(const char *name, const ip_addr_t *addr, void *arg)
{
    (void)name;
    (void)arg;

    if (!addr || http_state.state != HTTP_DNS_WAIT) {
        modd_log("http: dns failed");
        http_finish(-1);
        return;
    }

    {
        uint32_t a = ip4_addr_get_u32(ip_2_ip4(addr));
        char ipbuf[20];
        uint32_t p = 0, octet, j;
        for (j = 0; j < 4; j++) {
            octet = (a >> (j * 8)) & 0xff;
            if (octet >= 100) ipbuf[p++] = (char)('0' + octet / 100);
            if (octet >= 10)  ipbuf[p++] = (char)('0' + (octet / 10) % 10);
            ipbuf[p++] = (char)('0' + octet % 10);
            if (j < 3) ipbuf[p++] = '.';
        }
        ipbuf[p] = 0;
        modd_log("dns: ok");
        modd_log(ipbuf);
    }
    http_state.server_ip = *addr;
    http_state.pcb = tcp_new();
    if (!http_state.pcb) {
        http_finish(-1);
        return;
    }

    tcp_arg(http_state.pcb, 0);
    tcp_recv(http_state.pcb, http_recv_cb);
    tcp_err(http_state.pcb, http_err_cb);

    {
        uint16_t port = http_state.port ? http_state.port : 80;
        modd_log_int("http: connect port=", (int32_t)port);
        http_state.state = HTTP_CONNECTING;
        if (tcp_connect(http_state.pcb, &http_state.server_ip,
                        port, http_connected_cb) != ERR_OK) {
            modd_log("http: connect failed");
            http_finish(-1);
        }
    }
}

/* ---- send HTTP request (after TCP connect or TLS handshake) ----------- */

static void http_send_request(struct tcp_pcb *tpcb)
{
    char req[512];
    uint32_t rlen = 0;
    const char *s;

    s = (http_state.method == HTTP_METHOD_POST) ? "POST " : "GET ";
    while (*s) req[rlen++] = *s++;
    s = http_state.path;
    while (*s && rlen < sizeof(req) - 200) req[rlen++] = *s++;
    s = " HTTP/1.1\r\nHost: ";
    while (*s) req[rlen++] = *s++;
    s = http_state.host;
    while (*s && rlen < sizeof(req) - 160) req[rlen++] = *s++;

    if (http_state.method == HTTP_METHOD_POST) {
        s = "\r\nContent-Type: application/json";
        while (*s && rlen < sizeof(req) - 140) req[rlen++] = *s++;

        if (http_state.auth) {
            s = "\r\nAuthorization: ";
            while (*s) req[rlen++] = *s++;
            s = http_state.auth;
            while (*s && rlen < sizeof(req) - 40) req[rlen++] = *s++;
        }

        /* Content-Length */
        s = "\r\nContent-Length: ";
        while (*s) req[rlen++] = *s++;
        {
            char cl[12];
            uint32_t v = http_state.req_body_len;
            uint32_t ci = 0, ri;
            if (v == 0) { cl[ci++] = '0'; }
            else { while (v) { cl[ci++] = (char)('0' + v % 10u); v /= 10u; } }
            for (ri = ci; ri > 0; ri--)
                req[rlen++] = cl[ri - 1];
        }
    }

    s = "\r\nConnection: close\r\n\r\n";
    while (*s) req[rlen++] = *s++;

    http_state.state = HTTP_RECV_HEADERS;
    http_state.buf_len = 0;
    http_state.body_offset = 0;
    http_state.status_code = 0;
    http_state.content_length = 0;
    http_state.have_content_length = 0;

#ifdef CONFIG_TLS
    if (http_state.use_tls) {
        int w1 = tls_write((const uint8_t *)req, rlen);
        modd_log_int("http: tls hdr wrote=", (int32_t)w1);
        if (http_state.method == HTTP_METHOD_POST && http_state.req_body && http_state.req_body_len) {
            int w2 = tls_write(http_state.req_body, http_state.req_body_len);
            modd_log_int("http: tls body wrote=", (int32_t)w2);
            modd_log_int("http: tls body wanted=", (int32_t)http_state.req_body_len);
        }
        return;
    }
#endif
    tcp_write(tpcb, req, (uint16_t)rlen, TCP_WRITE_FLAG_COPY);
    if (http_state.method == HTTP_METHOD_POST && http_state.req_body && http_state.req_body_len)
        tcp_write(tpcb, http_state.req_body, (uint16_t)http_state.req_body_len, TCP_WRITE_FLAG_COPY);
    tcp_output(tpcb);
}

/* ---- TCP connected callback ------------------------------------------- */

static err_t http_connected_cb(void *arg, struct tcp_pcb *tpcb, err_t err)
{
    (void)arg;

    if (err != ERR_OK || http_state.state != HTTP_CONNECTING) {
        modd_log("http: connect failed");
        http_finish(-1);
        return ERR_OK;
    }

    modd_log("http: connected");

#ifdef CONFIG_TLS
    if (http_state.use_tls) {
        http_state.state = HTTP_TLS_HANDSHAKE;
        if (tls_start(tpcb, http_state.host, http_tls_ready,
                      http_tls_data, http_tls_error, 0) != 0) {
            http_finish(-1);
        }
        return ERR_OK;
    }
#endif

    http_send_request(tpcb);
    return ERR_OK;
}

/* ---- TCP receive callback --------------------------------------------- */

static err_t http_recv_cb(void *arg, struct tcp_pcb *tpcb, struct pbuf *p,
                          err_t err)
{
    struct pbuf *q;
    (void)arg;
    (void)err;

#ifdef CONFIG_TLS
    if (http_state.use_tls && p) {
        /* Buffer encrypted data for the services task (16 KB stack) to
         * process.  BearSSL's ECDHE point multiplication overflows the
         * WiFi task's 6 KB stack if driven from this callback. */
        for (q = p; q != 0; q = q->next)
            tls_push((const uint8_t *)q->payload, (uint32_t)q->len);
        tcp_recved(tpcb, p->tot_len);
        pbuf_free(p);
        return ERR_OK;
    }
#endif

    if (!p) {
        /* server closed connection */
        if (http_state.dl_fp && http_state.dl_ring_rd != http_state.dl_ring_wr) {
            /* ring still has data — let http_poll drain it first */
            http_state.dl_done = 1;
            if (http_state.pcb) {
                tcp_arg(http_state.pcb, 0);
                tcp_recv(http_state.pcb, 0);
                tcp_err(http_state.pcb, 0);
                tcp_close(http_state.pcb);
                http_state.pcb = 0;
            }
            return ERR_OK;
        }
        int code = http_state.status_code > 0 ? http_state.status_code : -1;
        http_finish(code);
        return ERR_OK;
    }

    if (http_state.dl_fp && http_state.state == HTTP_RECV_BODY) {
        /* Streaming mode: push body data into the deferred-write ring.
           http_dl_flush() drains it to FatFs from the control tick,
           keeping synchronous SCSI writes out of the lwIP callback. */
        for (q = p; q != 0; q = q->next) {
            uint32_t avail = http_dl_ring_avail();
            uint32_t chunk = (uint32_t)q->len;
            if (chunk > avail) chunk = avail;
            if (chunk > 0)
                http_dl_ring_push((const uint8_t *)q->payload, chunk);
        }
        tcp_recved(tpcb, p->tot_len);
        pbuf_free(p);
        if (http_state.have_content_length) {
            uint32_t total_in = http_state.dl_written +
                ((http_state.dl_ring_wr + HTTP_DL_RING_SIZE - http_state.dl_ring_rd)
                 % HTTP_DL_RING_SIZE);
            if (total_in >= http_state.content_length)
                http_state.dl_done = 1;
        }
        return ERR_OK;
    }

    /* copy incoming data into buffer */
    for (q = p; q != 0; q = q->next) {
        uint32_t space = HTTP_BUF_SIZE - http_state.buf_len;
        uint32_t chunk = (uint32_t)q->len;
        if (chunk > space) chunk = space;
        if (chunk > 0) {
            memcpy(http_state.buf + http_state.buf_len,
                        (const uint8_t *)q->payload, chunk);
            http_state.buf_len += chunk;
        }
    }

    tcp_recved(tpcb, p->tot_len);
    pbuf_free(p);

    /* parse headers if we haven't found body yet */
    if (http_state.state == HTTP_RECV_HEADERS) {
        uint32_t body_off = http_find_body(http_state.buf, http_state.buf_len);
        if (body_off > 0) {
            http_state.body_offset = body_off;
            http_state.status_code = http_parse_status(http_state.buf, body_off);
            http_state.content_length = http_parse_content_length(
                http_state.buf, body_off, &http_state.have_content_length);
            http_state.have_chunked = http_parse_chunked(
                http_state.buf, body_off);
            http_state.state = HTTP_RECV_BODY;
            modd_log_int("http: status=", (int32_t)http_state.status_code);
            /* streaming: push initial body bytes from header buffer to ring */
            if (http_state.dl_fp && http_state.buf_len > body_off) {
                uint32_t init_body = http_state.buf_len - body_off;
                uint32_t avail = http_dl_ring_avail();
                if (init_body > avail) init_body = avail;
                if (init_body > 0)
                    http_dl_ring_push(http_state.buf + body_off, init_body);
            }
        }
    }

    /* check if body is complete */
    if (http_state.state == HTTP_RECV_BODY) {
        if (http_state.dl_fp) {
            /* completion handled by http_poll after ring drain */
        } else if (http_state.have_content_length) {
            uint32_t body_len = http_state.buf_len - http_state.body_offset;
            if (body_len >= http_state.content_length)
                http_finish(http_state.status_code);
        }
    }

    return ERR_OK;
}

/* ---- TCP error callback ----------------------------------------------- */

static void http_err_cb(void *arg, err_t err)
{
    (void)arg;
    (void)err;
    /* pcb is already freed by lwIP when err_cb fires */
    modd_log("http: tcp error");
    http_state.pcb = 0;
    http_finish(-1);
}

/* ---- public API ------------------------------------------------------- */

static void http_set_port(uint16_t p) { http_state.port = p; }
static void http_set_tls(uint8_t on) { http_state.use_tls = on; }
static void http_set_auth(const char *auth) { http_state.auth = auth; }

static int http_get(const char *host, const char *path,
                    http_done_cb cb, void *ctx)
{
    err_t dns_err;
    uint32_t i;

    if (http_state.state != HTTP_IDLE)
        return -1;

    modd_log(http_state.method == HTTP_METHOD_POST ? "http: POST" : "http: GET");
    modd_log(host);
    modd_log(path);
    /* copy host */
    for (i = 0; i < sizeof(http_state.host) - 1 && host[i]; i++)
        http_state.host[i] = host[i];
    http_state.host[i] = 0;

    /* copy path */
    for (i = 0; i < sizeof(http_state.path) - 1 && path[i]; i++)
        http_state.path[i] = path[i];
    http_state.path[i] = 0;

    http_state.cb = cb;
    http_state.ctx = ctx;
    http_state.buf_len = 0;
    http_state.dl_fp = 0;
    http_state.dl_written = 0;
    http_state.dl_ring_wr = 0;
    http_state.dl_ring_rd = 0;
    http_state.dl_done = 0;
    http_state.port = http_state.port ? http_state.port : 80;
#ifdef CONFIG_TLS
    if (http_state.port == 443)
        http_state.use_tls = 1;
#endif
    http_state.start_ms = fm1_ms;

    http_state.state = HTTP_DNS_WAIT;
    modd_log("dns: resolve");
    modd_log(http_state.host);
    dns_err = dns_gethostbyname(host, &http_state.server_ip, http_dns_cb, 0);

    if (dns_err == ERR_OK) {
        /* already cached -- go straight to connect */
        http_dns_cb(host, &http_state.server_ip, 0);
    } else if (dns_err != ERR_INPROGRESS) {
        http_state.state = HTTP_IDLE;
        return -1;
    }

    return 0;
}

static int http_download_to_file(const char *host, const char *path,
                                 FIL *fp, http_done_cb cb, void *ctx)
{
    if (http_get(host, path, cb, ctx) != 0)
        return -1;
    http_state.dl_fp = fp;
    http_state.dl_written = 0;
    return 0;
}

static int http_post(const char *host, const char *path,
                     const uint8_t *body, uint32_t body_len,
                     http_done_cb cb, void *ctx)
{
    http_state.method = HTTP_METHOD_POST;
    http_state.req_body = body;
    http_state.req_body_len = body_len;
    return http_get(host, path, cb, ctx);
}

static int http_busy(void)
{
    return http_state.state != HTTP_IDLE;
}

static void http_poll(void)
{
    uint32_t timeout;

#ifdef CONFIG_TLS
    tls_poll();
#endif

    if (http_state.state == HTTP_IDLE)
        return;

    /* drain deferred-write ring to FatFs (runs from control tick, safe for USB) */
    if (http_state.dl_fp)
        http_dl_flush();

    /* download complete: ring drained and all bytes received */
    if (http_state.dl_done && http_state.dl_ring_rd == http_state.dl_ring_wr) {
        http_state.dl_done = 0;
        http_finish(http_state.status_code);
        return;
    }

    timeout = http_state.dl_fp ? HTTP_DL_TIMEOUT_MS : HTTP_TIMEOUT_MS;
    if (fm1_ms - http_state.start_ms > timeout) {
        modd_log("http: timeout");
        http_finish(-1);
    }
}

#else /* !CONFIG_LWIP */

typedef void (*http_done_cb)(int status, const uint8_t *body,
                             uint32_t body_len, void *ctx);
static void http_set_port(uint16_t p) { (void)p; }
static void http_set_tls(uint8_t on) { (void)on; }
static void http_set_auth(const char *a) { (void)a; }
static int  http_get(const char *host, const char *path,
                     http_done_cb cb, void *ctx)
{ (void)host; (void)path; (void)cb; (void)ctx; return -1; }
static int  http_post(const char *host, const char *path,
                      const uint8_t *body, uint32_t body_len,
                      http_done_cb cb, void *ctx)
{ (void)host; (void)path; (void)body; (void)body_len; (void)cb; (void)ctx; return -1; }
static int  http_download_to_file(const char *host, const char *path,
                                  FIL *fp, http_done_cb cb, void *ctx)
{ (void)host; (void)path; (void)fp; (void)cb; (void)ctx; return -1; }
static int  http_busy(void) { return 0; }
static void http_poll(void) {}

#endif /* CONFIG_LWIP */
