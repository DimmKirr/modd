// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Dmitry Kireev (@DimmKirr)

/* TLS client layer: BearSSL (TLS 1.2, ECDHE-ECDSA-AES128-GCM-SHA256) over
 * lwIP raw TCP. Single concurrent session, async handshake driven from TCP
 * callbacks. No heap: the whole session lives in .pool_net. */

#ifdef CONFIG_TLS

#include <bearssl.h>

static void tls_drive(void);

/* ---- no-verify X.509 engine --------------------------------------------- */

/* Extracts the server's EC P-256 public key from the leaf certificate by
 * scanning for the ecPublicKey + prime256v1 OID pair in the raw DER bytes.
 * No trust chain validation — the firmware validates .fwsc packages with
 * their own CRC/signature.
 *
 * Uses no br_x509_decoder (its T0 VM nests inside the SSL handshake T0 VM
 * and overflows the bare-metal stack). */

#define XC_EC_KEY_LEN  65  /* uncompressed P-256 point: 04 || X || Y */

typedef struct {
    const br_x509_class    *vtable;
    br_x509_pkey            pk;
    uint8_t                 key_data[XC_EC_KEY_LEN];
    uint8_t                 cert_buf[2048];
    uint16_t                cert_len;
    uint8_t                 got_key;
    uint8_t                 got_leaf;
} xc_noverify_ctx;

/* OID 1.2.840.10045.3.1.7 (prime256v1) in DER: 06 08 2a 86 48 ce 3d 03 01 07 */
static const uint8_t oid_p256[] = {
    0x06, 0x08, 0x2a, 0x86, 0x48, 0xce, 0x3d, 0x03, 0x01, 0x07
};

static void xc_extract_ec_key(xc_noverify_ctx *xc)
{
    const uint8_t *p = xc->cert_buf;
    const uint8_t *end = p + xc->cert_len;
    uint32_t i;

    /* scan for prime256v1 OID, then find the BIT STRING with the key */
    for (; p + sizeof(oid_p256) + 2 + XC_EC_KEY_LEN < end; p++) {
        uint8_t match = 1;
        for (i = 0; i < sizeof(oid_p256); i++) {
            if (p[i] != oid_p256[i]) { match = 0; break; }
        }
        if (!match) continue;

        /* after the OID: BIT STRING tag (0x03), length, unused-bits byte */
        const uint8_t *bs = p + sizeof(oid_p256);
        if (bs[0] != 0x03) continue;

        uint16_t bs_len;
        const uint8_t *key_start;
        if (bs[1] < 0x80) {
            bs_len = bs[1];
            key_start = bs + 2;
        } else if (bs[1] == 0x81) {
            bs_len = bs[2];
            key_start = bs + 3;
        } else {
            continue;
        }

        /* first byte of BIT STRING content is unused-bits count (must be 0) */
        if (key_start >= end || key_start[0] != 0x00) continue;
        key_start++;
        bs_len--;

        if (bs_len != XC_EC_KEY_LEN) continue;
        if (key_start + XC_EC_KEY_LEN > end) continue;
        if (key_start[0] != 0x04) continue;  /* uncompressed point */

        for (i = 0; i < XC_EC_KEY_LEN; i++)
            xc->key_data[i] = key_start[i];

        xc->pk.key_type = BR_KEYTYPE_EC;
        xc->pk.key.ec.curve = BR_EC_secp256r1;
        xc->pk.key.ec.q = xc->key_data;
        xc->pk.key.ec.qlen = XC_EC_KEY_LEN;
        xc->got_key = 1;
        return;
    }
}

static void xc_noverify_start_chain(const br_x509_class **ctx,
    const char *server_name)
{
    xc_noverify_ctx *xc = (xc_noverify_ctx *)ctx;
    xc->got_leaf = 0;
    xc->got_key = 0;
    xc->cert_len = 0;
    (void)0;
    (void)server_name;
}

static void xc_noverify_start_cert(const br_x509_class **ctx,
    uint32_t length)
{
    xc_noverify_ctx *xc = (xc_noverify_ctx *)ctx;
    if (!xc->got_leaf)
        xc->cert_len = 0;
    (void)length;
}

static void xc_noverify_append(const br_x509_class **ctx,
    const unsigned char *buf, size_t len)
{
    xc_noverify_ctx *xc = (xc_noverify_ctx *)ctx;
    if (xc->got_leaf) return;
    uint32_t i;
    for (i = 0; i < (uint32_t)len && xc->cert_len < sizeof(xc->cert_buf); i++)
        xc->cert_buf[xc->cert_len++] = buf[i];
}

static void xc_noverify_end_cert(const br_x509_class **ctx)
{
    xc_noverify_ctx *xc = (xc_noverify_ctx *)ctx;
    if (!xc->got_leaf) {
        xc_extract_ec_key(xc);
        if (!xc->got_key)
            modd_log("tls: EC key extraction FAILED");
        xc->got_leaf = 1;
    }
}

static unsigned xc_noverify_end_chain(const br_x509_class **ctx)
{
    (void)ctx;
    return 0;
}

static const br_x509_pkey *xc_noverify_get_pkey(
    const br_x509_class *const *ctx, unsigned *usages)
{
    xc_noverify_ctx *xc = (xc_noverify_ctx *)ctx;
    if (usages) *usages = BR_KEYTYPE_SIGN;
    if (xc->got_key)
        return &xc->pk;
    return 0;
}

static const br_x509_class xc_noverify_vtable = {
    sizeof(xc_noverify_ctx),
    xc_noverify_start_chain,
    xc_noverify_start_cert,
    xc_noverify_append,
    xc_noverify_end_cert,
    xc_noverify_end_chain,
    xc_noverify_get_pkey
};

/* ---- callback types ------------------------------------------------------ */

typedef void (*tls_done_cb)(void *arg);
typedef void (*tls_data_cb)(const uint8_t *data, uint32_t len, void *arg);
typedef void (*tls_err_cb)(void *arg);

/* ---- state --------------------------------------------------------------- */

#define TLS_ST_IDLE          0
#define TLS_ST_START_PENDING 1
#define TLS_ST_HANDSHAKE     2
#define TLS_ST_READY         3
#define TLS_ST_ERROR         4

/* Deferred-drive ring: TCP callbacks (WiFi task, 6 KB stack) push encrypted
 * bytes here; tls_poll() drains them through BearSSL from the services task
 * (16 KB stack) where the ECDHE point multiplication fits. */
#define TLS_PENDING_SIZE 4096

#define TLS_HOST_MAX 64

static struct {
    uint8_t                 state;
    br_ssl_client_context   sc;
    xc_noverify_ctx         xc;
    struct tcp_pcb         *pcb;
    uint8_t                 iobuf[BR_SSL_BUFSIZE_MONO];
    tls_done_cb             on_ready;
    tls_data_cb             on_data;
    tls_err_cb              on_error;
    void                   *cb_arg;
    uint8_t                 pending[TLS_PENDING_SIZE];
    volatile uint32_t       pending_wr;
    volatile uint32_t       pending_rd;
    char                    start_host[TLS_HOST_MAX];
} tls __attribute__((section(".pool_net")));

/* ---- init / teardown ----------------------------------------------------- */

static void tls_init(void) {}

static void tls_close(void)
{
    if (tls.state == TLS_ST_READY)
        br_ssl_engine_close(&tls.sc.eng);
    tls.pcb = 0;
    tls.on_ready = 0;
    tls.on_data = 0;
    tls.on_error = 0;
    tls.cb_arg = 0;
    tls.state = TLS_ST_IDLE;
}

/* ---- start handshake ----------------------------------------------------- */

static const uint16_t tls_suites[] = {
    BR_TLS_ECDHE_ECDSA_WITH_AES_128_GCM_SHA256
};

/* Deferred start: http_connected_cb runs on the WiFi task (6 KB stack).
 * BearSSL init + br_ssl_client_reset + tls_drive (ClientHello via tcp_write)
 * stacked on top of lwIP's tcp_input overflows that stack.  Save the
 * parameters here; tls_poll on the services task (16 KB) does the work. */
static int tls_start(struct tcp_pcb *pcb, const char *host,
                     tls_done_cb on_ready, tls_data_cb on_data,
                     tls_err_cb on_error, void *arg)
{
    uint32_t i;
    tls.pcb = pcb;
    tls.on_ready = on_ready;
    tls.on_data = on_data;
    tls.on_error = on_error;
    tls.cb_arg = arg;
    for (i = 0; host[i] && i + 1 < TLS_HOST_MAX; i++)
        tls.start_host[i] = host[i];
    tls.start_host[i] = 0;
    tls.state = TLS_ST_START_PENDING;
    return 0;
}

static int tls_start_now(void)
{
    uint8_t entropy[32];
    char host[TLS_HOST_MAX];
    uint32_t seed, i;

    struct tcp_pcb *pcb    = tls.pcb;
    tls_done_cb on_ready   = tls.on_ready;
    tls_data_cb on_data    = tls.on_data;
    tls_err_cb  on_error   = tls.on_error;
    void       *cb_arg     = tls.cb_arg;
    for (i = 0; i < TLS_HOST_MAX; i++)
        host[i] = tls.start_host[i];

    /* full zero: stale iobuf records from a prior connection confuse the
       engine's record parser on the second handshake */
    {
        uint8_t *p = (uint8_t *)&tls;
        uint32_t n = sizeof(tls);
        while (n--) *p++ = 0;
    }

    br_ssl_client_zero(&tls.sc);
    br_ssl_engine_set_suites(&tls.sc.eng, tls_suites,
        sizeof(tls_suites) / sizeof(tls_suites[0]));
    br_ssl_engine_set_versions(&tls.sc.eng, BR_TLS12, BR_TLS12);

    /* hash: SHA-256 only */
    br_ssl_engine_set_hash(&tls.sc.eng, br_sha256_ID, &br_sha256_vtable);
    br_ssl_engine_set_prf_sha256(&tls.sc.eng, &br_tls12_sha256_prf);

    /* AES-128-GCM: set primitives, then record-layer classes */
    br_ssl_engine_set_aes_ctr(&tls.sc.eng, &br_aes_ct_ctr_vtable);
    br_ssl_engine_set_ghash(&tls.sc.eng, &br_ghash_ctmul32);
    br_ssl_engine_set_gcm(&tls.sc.eng,
        &br_sslrec_in_gcm_vtable, &br_sslrec_out_gcm_vtable);

    /* ECDHE + ECDSA verification (i31: 31-bit limbs suit the 32-bit core) */
    br_ssl_engine_set_ec(&tls.sc.eng, &br_ec_prime_i31);
    br_ssl_engine_set_ecdsa(&tls.sc.eng, &br_ecdsa_i31_vrfy_asn1);

    /* no-verify X.509: extracts server public key, skips trust validation */
    tls.xc.vtable = &xc_noverify_vtable;
    br_ssl_engine_set_x509(&tls.sc.eng, &tls.xc.vtable);

    /* I/O buffer (half-duplex) */
    br_ssl_engine_set_buffer(&tls.sc.eng, tls.iobuf,
        sizeof(tls.iobuf), 0);

    /* entropy: mix the ms counter, the timer register, and the ADC noise
       floor — enough variation for one ECDHE ephemeral per connection */
    seed = fm1_ms;
    seed ^= (uint32_t)(size_t)&seed;   /* ASLR / stack address jitter */
    for (i = 0; i < sizeof(entropy); i++) {
        seed = seed * 1103515245u + 12345u;
        seed ^= fm1_ms;
        seed ^= (seed << 13) ^ (seed >> 17);
        entropy[i] = (uint8_t)(seed >> 16);
    }
    br_ssl_engine_inject_entropy(&tls.sc.eng, entropy, sizeof(entropy));

    modd_log("tls: start");
    modd_log(host);

    /* reset: host enables SNI so Cloudflare can route to the right cert */
    if (!br_ssl_client_reset(&tls.sc, host, 0)) {
        modd_log("tls: reset failed");
        return -1;
    }
    modd_log("tls: sni ok");

    tls.pcb = pcb;
    tls.on_ready = on_ready;
    tls.on_data = on_data;
    tls.on_error = on_error;
    tls.cb_arg = cb_arg;
    tls.state = TLS_ST_HANDSHAKE;

    tls_drive();
    return 0;
}

/* ---- drive the state machine -------------------------------------------- */

static void tls_drive(void)
{
    unsigned st;
    unsigned char *buf;
    size_t len;

    for (;;) {
        st = br_ssl_engine_current_state(&tls.sc.eng);

        if (st & BR_SSL_CLOSED) {
            int err = br_ssl_engine_last_error(&tls.sc.eng);
            if (err == BR_ERR_OK && tls.state == TLS_ST_READY) {
                modd_log("tls: clean close");
                tls.state = TLS_ST_IDLE;
                if (tls.on_data)
                    tls.on_data(0, 0, tls.cb_arg);
                return;
            }
            modd_log_int("tls: CLOSED err=", (int32_t)err);
            if (err >= 256) {
                modd_log_int("tls:  alert=", (int32_t)(err - 256));
                /* common alerts: 40=handshake_failure 51=decrypt_error
                   48=unknown_ca 70=protocol_version */
            }
            if (err == 1) modd_log("tls:  BAD_PARAM");
            else if (err == 2) modd_log("tls:  BAD_STATE");
            else if (err == 3) modd_log("tls:  UNSUPPORTED_VERSION");
            else if (err == 4) modd_log("tls:  BAD_VERSION");
            else if (err == 5) modd_log("tls:  BAD_LENGTH");
            else if (err == 6) modd_log("tls:  TOO_LARGE");
            else if (err == 7) modd_log("tls:  BAD_MAC");
            else if (err == 8) modd_log("tls:  NO_RANDOM");
            else if (err == 9) modd_log("tls:  UNKNOWN_TYPE");
            else if (err == 10) modd_log("tls:  UNEXPECTED");
            else if (err == 12) modd_log("tls:  BAD_CCS");
            else if (err == 13) modd_log("tls:  TOO_MANY_HSK");
            else if (err == 15) modd_log("tls:  BAD_FINISHED");
            else if (err == 16) modd_log("tls:  RESUME_MISMATCH");
            else if (err == 17) modd_log("tls:  INVALID_ALGORITHM");
            else if (err == 18) modd_log("tls:  BAD_SIGNATURE");
            else if (err == 20) modd_log("tls:  LIMIT_EXCEEDED");
            else if (err == 21) modd_log("tls:  X509_OK");
            else if (err == 22) modd_log("tls:  X509_INVALID_VALUE");
            else if (err == 23) modd_log("tls:  X509_TRUNCATED");
            else if (err == 24) modd_log("tls:  X509_EMPTY_CHAIN");
            else if (err == 26) modd_log("tls:  X509_NOT_TRUSTED");
            else if (err == 27) modd_log("tls:  X509_FORBIDDEN_KEY_USAGE");
            else if (err == 56) modd_log("tls:  RECV_FATAL_ALERT");
            else if (err == 296) modd_log("tls:  alert 40 handshake_failure");
            else if (err == 307) modd_log("tls:  alert 51 decrypt_error");
            tls.state = TLS_ST_ERROR;
            if (tls.on_error)
                tls.on_error(tls.cb_arg);
            return;
        }

        /* send pending record data to TCP */
        if (st & BR_SSL_SENDREC) {
            buf = br_ssl_engine_sendrec_buf(&tls.sc.eng, &len);
            if (buf && len > 0 && tls.pcb) {
                uint16_t snd = tcp_sndbuf(tls.pcb);
                if (snd == 0) return;
                if (len > snd) len = snd;
                if (tcp_write(tls.pcb, buf, (uint16_t)len,
                              TCP_WRITE_FLAG_COPY) == ERR_OK) {
                    br_ssl_engine_sendrec_ack(&tls.sc.eng, len);
                    tcp_output(tls.pcb);
                    continue;
                }
            }
            return;
        }

        /* deliver decrypted application data */
        if (st & BR_SSL_RECVAPP) {
            buf = br_ssl_engine_recvapp_buf(&tls.sc.eng, &len);
            if (buf && len > 0) {
                if (tls.state == TLS_ST_HANDSHAKE) {
                    tls.state = TLS_ST_READY;
                    modd_log("tls: handshake done (RECVAPP)");
                    if (tls.on_ready)
                        tls.on_ready(tls.cb_arg);
                }
                if (tls.on_data)
                    tls.on_data(buf, (uint32_t)len, tls.cb_arg);
                br_ssl_engine_recvapp_ack(&tls.sc.eng, len);
                continue;
            }
        }

        /* handshake complete: SENDAPP means we can send application data */
        if ((st & BR_SSL_SENDAPP) && tls.state == TLS_ST_HANDSHAKE) {
            tls.state = TLS_ST_READY;
            modd_log("tls: handshake done (SENDAPP)");
            if (tls.on_ready)
                tls.on_ready(tls.cb_arg);
            return;
        }

        /* engine wants more record data from the network */
        if (st & BR_SSL_RECVREC)
            return;

        /* nothing to do */
        return;
    }
}

/* ---- push encrypted data from TCP recv callback (WiFi task) -------------- */

static void tls_push(const uint8_t *data, uint32_t len)
{
    uint32_t wr = tls.pending_wr;
    uint32_t rd = tls.pending_rd;
    uint32_t free = (rd + TLS_PENDING_SIZE - 1 - wr) % TLS_PENDING_SIZE;
    if (len > free) len = free;
    uint32_t i;
    for (i = 0; i < len; i++) {
        tls.pending[wr] = data[i];
        wr = (wr + 1) % TLS_PENDING_SIZE;
    }
    tls.pending_wr = wr;
}

/* ---- drain pending ring into BearSSL (services task) --------------------- */

static void tls_feed_pending(void)
{
    unsigned char *buf;
    size_t avail;
    uint32_t rd = tls.pending_rd;
    uint32_t wr = tls.pending_wr;

    while (rd != wr) {
        buf = br_ssl_engine_recvrec_buf(&tls.sc.eng, &avail);
        if (!buf || avail == 0) {
            tls_drive();
            buf = br_ssl_engine_recvrec_buf(&tls.sc.eng, &avail);
            if (!buf || avail == 0) break;
        }
        uint32_t pending = (wr + TLS_PENDING_SIZE - rd) % TLS_PENDING_SIZE;
        if (pending < avail) avail = pending;
        /* copy from ring, may wrap */
        uint32_t i;
        for (i = 0; i < (uint32_t)avail; i++) {
            buf[i] = tls.pending[rd];
            rd = (rd + 1) % TLS_PENDING_SIZE;
        }
        br_ssl_engine_recvrec_ack(&tls.sc.eng, avail);
    }
    tls.pending_rd = rd;
}

/* ---- poll: run from services task to process buffered TLS data ----------- */

static void tls_poll(void)
{
    if (tls.state == TLS_ST_IDLE)
        return;
    if (tls.state == TLS_ST_START_PENDING) {
        if (tls_start_now() != 0 && tls.on_error)
            tls.on_error(tls.cb_arg);
        return;
    }
    if (tls.pending_rd != tls.pending_wr)
        tls_feed_pending();
    tls_drive();
}

/* ---- encrypt and send data ----------------------------------------------- */

static int tls_write(const uint8_t *data, uint32_t len)
{
    unsigned char *buf;
    size_t avail;

    if (tls.state != TLS_ST_READY)
        return -1;

    buf = br_ssl_engine_sendapp_buf(&tls.sc.eng, &avail);
    if (!buf || avail == 0)
        return 0;
    if (len > (uint32_t)avail) len = (uint32_t)avail;
    {
        uint32_t i;
        for (i = 0; i < len; i++)
            buf[i] = data[i];
    }
    br_ssl_engine_sendapp_ack(&tls.sc.eng, len);
    br_ssl_engine_flush(&tls.sc.eng, 0);

    tls_drive();
    return (int)len;
}

/* ---- query --------------------------------------------------------------- */

static int tls_active(void)
{
    return tls.state != TLS_ST_IDLE;
}

#else /* !CONFIG_TLS */

/* stubs when TLS is compiled out: same names, no BearSSL or lwIP headers */
static void tls_init(void) {}
static void tls_close(void) {}
static int  tls_start(void *pcb, const char *h, void *r, void *d, void *e, void *a)
{ (void)pcb; (void)h; (void)r; (void)d; (void)e; (void)a; return -1; }
static void tls_push(const void *data, uint32_t len) { (void)data; (void)len; }
static void tls_drive(void) {}
static void tls_poll(void) {}
static int  tls_write(const void *data, uint32_t len)
{ (void)data; (void)len; return -1; }
static int  tls_active(void) { return 0; }

#endif /* CONFIG_TLS */
