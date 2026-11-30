// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Dmitry Kireev (@DimmKirr)

/* Async LLM client: POST to OpenRouter (or compatible API) over HTTPS.
 * Builds the chat completion JSON, sends it directly, parses the response.
 * Single concurrent request, callback-driven, no malloc. */

#ifdef CONFIG_LLM

#ifndef CONFIG_LLM_API_URL
#define CONFIG_LLM_API_URL "https://openrouter.ai/api/v1/chat/completions"
#endif
#ifndef CONFIG_LLM_MODEL
#define CONFIG_LLM_MODEL "deepseek/deepseek-v4.1-flash-1017"
#endif
#ifndef CONFIG_OPENROUTER_API_KEY
#define CONFIG_OPENROUTER_API_KEY ""
#endif

/* ---- LLM response data ------------------------------------------------- */

#define LLM_TEXT_MAX     1024
#define LLM_REQ_MAX      1536

struct llm_data {
    char     text[LLM_TEXT_MAX];
    uint32_t text_len;
    uint32_t updated_ms;
    uint8_t  valid;
    uint8_t  error;
    uint8_t  state;
    uint8_t  _pad;
    uint32_t start_ms;
    uint8_t  has_need;
};

/* ---- state machine ------------------------------------------------------ */

#define LLM_IDLE     0
#define LLM_FETCH    1
#define LLM_WAIT     2
#define LLM_DONE     3

#define LLM_TIMEOUT_MS  60000u

static struct llm_data llm_dat;
#define llm_state     llm_dat.state
#define llm_start_ms  llm_dat.start_ms
#define llm_has_need  llm_dat.has_need

/* parsed from CONFIG_LLM_API_URL */
static char     llm_api_host[64];
static char     llm_api_path[96];
static uint16_t llm_api_port;
static uint8_t  llm_api_tls;

/* request body buffer (kept alive until callback) */
static uint8_t  llm_req_buf[LLM_REQ_MAX];
static uint32_t llm_req_len;

/* auth header: "Bearer <key>" */
static char     llm_auth[128];

/* ---- JSON escape (no stdlib) -------------------------------------------- */

static uint32_t llm_json_escape(char *dst, uint32_t dst_max, const char *src)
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

/* ---- build OpenRouter chat completion JSON ------------------------------ */

static uint32_t llm_append(uint8_t *buf, uint32_t pos, uint32_t max, const char *s)
{
    while (*s && pos + 1 < max)
        buf[pos++] = (uint8_t)*s++;
    return pos;
}

static uint32_t llm_append_int(uint8_t *buf, uint32_t pos, uint32_t max, uint32_t v)
{
    char tmp[12];
    uint32_t n = 0, i;
    if (v == 0) { if (pos + 1 < max) buf[pos++] = '0'; return pos; }
    while (v) { tmp[n++] = (char)('0' + v % 10u); v /= 10u; }
    for (i = n; i > 0 && pos + 1 < max; i--)
        buf[pos++] = (uint8_t)tmp[i - 1u];
    return pos;
}

static int llm_build_request(const char *prompt, uint32_t max_tokens)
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

/* ---- parse API URL ------------------------------------------------------ */

static void llm_parse_api_url(void)
{
    const char *url = CONFIG_LLM_API_URL;
    const char *p = url;
    uint32_t i;
    uint8_t is_https = 0;

    if (p[0] == 'h' && p[1] == 't' && p[2] == 't' && p[3] == 'p') {
        p += 4;
        if (*p == 's') { is_https = 1; p++; }
        if (p[0] == ':' && p[1] == '/' && p[2] == '/') p += 3;
    }

    i = 0;
    while (*p && *p != ':' && *p != '/' && i + 1 < sizeof(llm_api_host))
        llm_api_host[i++] = *p++;
    llm_api_host[i] = 0;

    llm_api_port = is_https ? 443 : 80;
    llm_api_tls  = is_https;
    if (*p == ':') {
        uint16_t port = 0;
        p++;
        while (*p >= '0' && *p <= '9')
            port = port * 10 + (uint16_t)(*p++ - '0');
        if (port > 0) llm_api_port = port;
    }

    i = 0;
    if (*p == '/') {
        while (*p && i + 1 < sizeof(llm_api_path))
            llm_api_path[i++] = *p++;
    } else {
        llm_api_path[i++] = '/';
    }
    llm_api_path[i] = 0;
}

/* ---- response callback -------------------------------------------------- */

static void llm_response_cb(int status, const uint8_t *body,
                             uint32_t body_len, void *ctx)
{
    (void)ctx;

    if (status != 200 || !body || body_len == 0) {
        modd_log_int("llm: failed status=", (int32_t)status);
        if (body && body_len > 0) {
            uint32_t off = 0;
            uint32_t lines = 0;
            while (off < body_len && lines < 8) {
                char err[48];
                uint32_t n = body_len - off;
                uint32_t j;
                if (n > 46) n = 46;
                for (j = 0; j < n; j++)
                    err[j] = (body[off + j] >= 0x20 && body[off + j] < 0x7F)
                             ? (char)body[off + j] : '.';
                err[n] = 0;
                modd_log(err);
                off += n;
                lines++;
            }
        }
        llm_dat.error = 1;
        llm_state = LLM_IDLE;
        return;
    }

    /* extract choices[0].message.content from OpenRouter response */
    {
        char tmp[LLM_TEXT_MAX];
        uint32_t n = mini_json_extract(body, body_len, "content", tmp, sizeof(tmp));
        if (n > 0) {
            uint32_t i;
            uint32_t lim = n < LLM_TEXT_MAX - 1 ? n : LLM_TEXT_MAX - 1;
            for (i = 0; i < lim; i++)
                llm_dat.text[i] = tmp[i];
            llm_dat.text[lim] = 0;
            llm_dat.text_len = lim;
            llm_dat.valid = 1;
            llm_dat.error = 0;
            llm_dat.updated_ms = fm1_ms;
            modd_log_int("llm: ok len=", (int32_t)lim);
        } else {
            modd_log("llm: response missing content field");
            llm_dat.error = 1;
        }
    }

    llm_state = LLM_DONE;
}

/* ---- public API --------------------------------------------------------- */

static void llm_init(void)
{
    llm_state = LLM_IDLE;
    llm_dat.valid = 0;
    llm_dat.error = 0;
    llm_dat.text[0] = 0;
    llm_dat.text_len = 0;

    llm_parse_api_url();

    /* build "Bearer <key>" auth header */
    {
        const char *key = CONFIG_OPENROUTER_API_KEY;
        uint32_t i = 0;
        const char *s = "Bearer ";
        while (*s && i + 1 < sizeof(llm_auth))
            llm_auth[i++] = *s++;
        while (*key && i + 1 < sizeof(llm_auth))
            llm_auth[i++] = *key++;
        llm_auth[i] = 0;
    }
}

static int llm_generate(const char *prompt)
{
    if (llm_state == LLM_FETCH || llm_state == LLM_WAIT)
        return -1;
    if (!llm_api_host[0]) {
        modd_log("llm: no api host");
        return -1;
    }

    if (llm_build_request(prompt, 256) != 0) {
        modd_log("llm: request build failed");
        return -1;
    }

    if (!llm_has_need) { net_need(); llm_has_need = 1; }
    llm_state = LLM_FETCH;
    llm_start_ms = fm1_ms;
    llm_dat.valid = 0;
    llm_dat.error = 0;
    modd_log("llm: generate");
    return 0;
}

static void llm_poll(void)
{
    if (llm_has_need && llm_state != LLM_FETCH && llm_state != LLM_WAIT) {
        llm_has_need = 0;
        net_release();
    }
    switch (llm_state) {

    case LLM_FETCH:
        if (http_busy()) break;

        http_set_port(llm_api_port);
        if (llm_api_tls) http_set_tls(1);
        http_set_auth(llm_auth);
        if (http_post(llm_api_host, llm_api_path,
                      llm_req_buf, llm_req_len,
                      llm_response_cb, 0) == 0) {
            modd_log("llm: POST started");
            llm_state = LLM_WAIT;
        } else {
            modd_log("llm: POST failed to start");
            llm_state = LLM_IDLE;
            llm_dat.error = 1;
        }
        break;

    case LLM_WAIT:
        if (fm1_ms - llm_start_ms > LLM_TIMEOUT_MS) {
            modd_log("llm: timeout");
            llm_dat.error = 1;
            llm_state = LLM_IDLE;
        }
        break;

    case LLM_DONE:
    case LLM_IDLE:
        break;
    }
}

static int llm_busy(void)
{
    return llm_state == LLM_FETCH || llm_state == LLM_WAIT;
}

static const struct llm_data *llm_get(void)
{
    return &llm_dat;
}

#else /* !CONFIG_LLM */

#define LLM_TEXT_MAX 1

struct llm_data {
    char     text[LLM_TEXT_MAX];
    uint32_t text_len;
    uint32_t updated_ms;
    uint8_t  valid;
    uint8_t  error;
    uint8_t  state;
    uint8_t  _pad;
    uint32_t start_ms;
    uint8_t  has_need;
};

static struct llm_data llm_dat;
#define llm_state     llm_dat.state
static void llm_init(void) {}
static int  llm_generate(const char *prompt) { (void)prompt; return -1; }
static void llm_poll(void) {}
static int  llm_busy(void) { return 0; }
static const struct llm_data *llm_get(void) { return &llm_dat; }

#endif /* CONFIG_LLM */
