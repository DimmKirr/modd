# cffi out-of-line build definition for the LLM/HTTP request builders.
# Called by simulator.net.llm at first import — compiles once, caches the .so.

import cffi

ffi = cffi.FFI()

ffi.cdef("""
    extern uint8_t  llm_req_buf[1536];
    extern uint32_t llm_req_len;

    int llm_build_request(const char *prompt, uint32_t max_tokens);

    uint32_t http_build_headers(const char *method, const char *host,
                                const char *path, const char *auth,
                                const char *content_type,
                                uint32_t body_len,
                                char *out, uint32_t out_max);

    int      http_parse_status(const uint8_t *data, uint32_t len);
    uint32_t http_find_body(const uint8_t *data, uint32_t len);
    uint32_t http_parse_content_length(const uint8_t *hdr, uint32_t hdr_len,
                                       uint8_t *found);

    /* HTTP response state machine — simulates http_tls_data accumulation */
    #define SIM_HTTP_BUF_SIZE 2048
    #define SIM_HTTP_RECV_HEADERS 0
    #define SIM_HTTP_RECV_BODY    1
    #define SIM_HTTP_DONE         2

    typedef struct {
        uint8_t  buf[2048];
        uint32_t buf_len;
        uint32_t body_offset;
        int      status_code;
        uint32_t content_length;
        uint8_t  have_content_length;
        uint8_t  have_chunked;
        uint8_t  state;
        uint8_t  finished;
        int      finish_status;
    } sim_http_state_t;

    extern sim_http_state_t sim_http;

    void sim_http_reset(void);
    void sim_http_feed(const uint8_t *data, uint32_t len);
    void sim_http_close(void);
    int  sim_http_is_done(void);
    int  sim_http_status(void);
    const uint8_t *sim_http_body(uint32_t *out_len);
""")

# The C source is the EXACT code from firmware/src/net/llm.c lines 66-123
# and firmware/src/net/http.c lines 378-419, with `static` removed and
# CONFIG_LLM_MODEL inlined.
ffi.set_source("_llm_cffi", r"""
#include <stdint.h>
#include <string.h>

/* ---- from firmware/src/net/llm.c ---- */

#define LLM_REQ_MAX 1536
#define CONFIG_LLM_MODEL "deepseek/deepseek-v4.1-flash-1017"

uint8_t  llm_req_buf[LLM_REQ_MAX];
uint32_t llm_req_len;

uint32_t llm_json_escape(char *dst, uint32_t dst_max, const char *src)
{
    uint32_t di = 0;
    while (*src && di + 6 < dst_max) {
        uint8_t c = (uint8_t)*src;
        if (c == '"')       { dst[di++] = '\\'; dst[di++] = '"'; }
        else if (c == '\\') { dst[di++] = '\\'; dst[di++] = '\\'; }
        else if (c == '\n') { dst[di++] = '\\'; dst[di++] = 'n'; }
        else if (c == '\r') { dst[di++] = '\\'; dst[di++] = 'r'; }
        else if (c == '\t') { dst[di++] = '\\'; dst[di++] = 't'; }
        else if (c < 0x20)  { /* skip control chars */ }
        else                { dst[di++] = (char)c; }
        src++;
    }
    dst[di] = 0;
    return di;
}

uint32_t llm_append(uint8_t *buf, uint32_t pos, uint32_t max, const char *s)
{
    while (*s && pos + 1 < max)
        buf[pos++] = (uint8_t)*s++;
    return pos;
}

uint32_t llm_append_int(uint8_t *buf, uint32_t pos, uint32_t max, uint32_t v)
{
    char tmp[12];
    uint32_t n = 0, i;
    if (v == 0) { if (pos + 1 < max) buf[pos++] = '0'; return pos; }
    while (v) { tmp[n++] = (char)('0' + v % 10u); v /= 10u; }
    for (i = n; i > 0 && pos + 1 < max; i--)
        buf[pos++] = (uint8_t)tmp[i - 1u];
    return pos;
}

int llm_build_request(const char *prompt, uint32_t max_tokens)
{
    static char esc[768];
    uint32_t p = 0;

    llm_json_escape(esc, sizeof(esc), prompt);

    p = llm_append(llm_req_buf, p, LLM_REQ_MAX,
        "{\"model\":\"" CONFIG_LLM_MODEL "\","
        "\"max_tokens\":");
    p = llm_append_int(llm_req_buf, p, LLM_REQ_MAX, max_tokens);
    p = llm_append(llm_req_buf, p, LLM_REQ_MAX,
        ",\"messages\":[{\"role\":\"user\",\"content\":\"");
    p = llm_append(llm_req_buf, p, LLM_REQ_MAX, esc);
    p = llm_append(llm_req_buf, p, LLM_REQ_MAX, "\"}]}");

    if (p + 1 >= LLM_REQ_MAX) return -1;
    llm_req_buf[p] = 0;
    llm_req_len = p;
    return 0;
}

/* ---- from firmware/src/net/http.c: header construction ---- */

uint32_t http_build_headers(const char *method, const char *host,
                            const char *path, const char *auth,
                            const char *content_type,
                            uint32_t body_len,
                            char *out, uint32_t out_max)
{
    uint32_t rlen = 0;
    const char *s;

    s = method;
    while (*s) out[rlen++] = *s++;
    out[rlen++] = ' ';
    s = path;
    while (*s && rlen < out_max - 200) out[rlen++] = *s++;
    s = " HTTP/1.1\r\nHost: ";
    while (*s) out[rlen++] = *s++;
    s = host;
    while (*s && rlen < out_max - 160) out[rlen++] = *s++;

    if (content_type) {
        s = "\r\nContent-Type: ";
        while (*s && rlen < out_max - 140) out[rlen++] = *s++;
        s = content_type;
        while (*s && rlen < out_max - 120) out[rlen++] = *s++;
    }

    if (auth) {
        s = "\r\nAuthorization: ";
        while (*s) out[rlen++] = *s++;
        s = auth;
        while (*s && rlen < out_max - 40) out[rlen++] = *s++;
    }

    if (body_len > 0) {
        s = "\r\nContent-Length: ";
        while (*s) out[rlen++] = *s++;
        {
            char cl[12];
            uint32_t v = body_len;
            uint32_t ci = 0, ri;
            if (v == 0) { cl[ci++] = '0'; }
            else { while (v) { cl[ci++] = (char)('0' + v % 10u); v /= 10u; } }
            for (ri = ci; ri > 0; ri--)
                out[rlen++] = cl[ri - 1];
        }
    }

    s = "\r\nConnection: close\r\n\r\n";
    while (*s) out[rlen++] = *s++;

    return rlen;
}

/* ---- from firmware/src/net/http.c: response parsers (verbatim) ---- */

int http_parse_status(const uint8_t *data, uint32_t len)
{
    uint32_t i = 0;
    int code = 0;
    while (i < len && data[i] != ' ') i++;
    if (i >= len) return -1;
    i++;
    if (i + 3 > len) return -1;
    code = (data[i] - '0') * 100 + (data[i+1] - '0') * 10 + (data[i+2] - '0');
    return code;
}

uint32_t http_find_body(const uint8_t *data, uint32_t len)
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

uint32_t http_parse_content_length(const uint8_t *hdr, uint32_t hdr_len,
                                   uint8_t *found)
{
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
            if (a >= 'A' && a <= 'Z') a += 32;
            if (b >= 'A' && b <= 'Z') b += 32;
            if (a != b) { match = 0; break; }
        }
        if (!match) continue;
        j = i + nlen;
        while (j < hdr_len && hdr[j] == ' ') j++;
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

/* ---- parse Transfer-Encoding: chunked (from http.c) ---- */

uint8_t http_parse_chunked(const uint8_t *hdr, uint32_t hdr_len)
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

/* ---- decode chunked body in-place (from http.c) ---- */

uint32_t http_decode_chunked(uint8_t *body, uint32_t body_len)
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

/* ---- HTTP response state machine (from http_tls_data in http.c) ---- */

#define SIM_HTTP_BUF_SIZE 2048
#define SIM_HTTP_RECV_HEADERS 0
#define SIM_HTTP_RECV_BODY    1
#define SIM_HTTP_DONE         2

typedef struct {
    uint8_t  buf[SIM_HTTP_BUF_SIZE];
    uint32_t buf_len;
    uint32_t body_offset;
    int      status_code;
    uint32_t content_length;
    uint8_t  have_content_length;
    uint8_t  have_chunked;
    uint8_t  state;
    uint8_t  finished;
    int      finish_status;
} sim_http_state_t;

sim_http_state_t sim_http;

static void sim_http_finish(void)
{
    if (sim_http.have_chunked && sim_http.body_offset > 0 &&
        sim_http.buf_len > sim_http.body_offset) {
        uint32_t raw_len = sim_http.buf_len - sim_http.body_offset;
        uint32_t decoded = http_decode_chunked(
            sim_http.buf + sim_http.body_offset, raw_len);
        sim_http.buf_len = sim_http.body_offset + decoded;
    }
    sim_http.finished = 1;
    sim_http.finish_status = sim_http.status_code;
    sim_http.state = SIM_HTTP_DONE;
}

void sim_http_reset(void)
{
    uint32_t i;
    for (i = 0; i < sizeof(sim_http); i++)
        ((uint8_t *)&sim_http)[i] = 0;
}

void sim_http_feed(const uint8_t *data, uint32_t len)
{
    if (sim_http.finished) return;

    uint32_t space = SIM_HTTP_BUF_SIZE - sim_http.buf_len;
    uint32_t chunk = len > space ? space : len;
    if (chunk > 0) {
        uint32_t i;
        for (i = 0; i < chunk; i++)
            sim_http.buf[sim_http.buf_len + i] = data[i];
        sim_http.buf_len += chunk;
    }

    if (sim_http.state == SIM_HTTP_RECV_HEADERS) {
        uint32_t body_off = http_find_body(sim_http.buf, sim_http.buf_len);
        if (body_off > 0) {
            sim_http.body_offset = body_off;
            sim_http.status_code = http_parse_status(sim_http.buf, body_off);
            sim_http.content_length = http_parse_content_length(
                sim_http.buf, body_off, &sim_http.have_content_length);
            sim_http.have_chunked = http_parse_chunked(
                sim_http.buf, body_off);
            sim_http.state = SIM_HTTP_RECV_BODY;
        }
    }

    if (sim_http.state == SIM_HTTP_RECV_BODY) {
        if (sim_http.have_content_length) {
            uint32_t body_len = sim_http.buf_len - sim_http.body_offset;
            if (body_len >= sim_http.content_length)
                sim_http_finish();
        }
    }
}

void sim_http_close(void)
{
    if (sim_http.finished) return;
    if (sim_http.state == SIM_HTTP_RECV_BODY)
        sim_http_finish();
}

int sim_http_is_done(void) { return sim_http.finished; }
int sim_http_status(void)  { return sim_http.finish_status; }

const uint8_t *sim_http_body(uint32_t *out_len)
{
    if (sim_http.body_offset > 0 && sim_http.buf_len > sim_http.body_offset) {
        *out_len = sim_http.buf_len - sim_http.body_offset;
        return sim_http.buf + sim_http.body_offset;
    }
    *out_len = 0;
    return sim_http.buf;
}
""")

if __name__ == "__main__":
    ffi.compile(verbose=True)
