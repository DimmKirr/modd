// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Dmitry Kireev (@DimmKirr)
/* LLM: OpenRouter demo — press a key, get a famous song in that key. */

static const char *const LLM_NOTE_NAMES[] = {
    "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"
};

#define LLM_PAGE_IDLE     0
#define LLM_PAGE_ASKING   1
#define LLM_PAGE_DONE     2
#define LLM_PAGE_ERROR    3
#define LLM_BODY_MAX      160

static struct {
    char      title[8];
    char      body[LLM_BODY_MAX];
    uint8_t   show_hint;
    uint8_t   state;
    uint8_t   last_note;      /* 0..11 */
    char      prompt[128];
} lvt_llm;

static void lvt_llm_ask(uint8_t note12)
{
    lvt_llm.last_note = note12;
    cv_snprintf(lvt_llm.prompt, sizeof lvt_llm.prompt,
        "Name one famous song in the key of %s major. "
        "Reply with only the song title and artist, nothing else.",
        LLM_NOTE_NAMES[note12 % 12u]);

    if (llm_generate(lvt_llm.prompt) == 0) {
        lvt_llm.state = LLM_PAGE_ASKING;
        toast_status("ASKING...");
        cv_snprintf(lvt_llm.title, sizeof lvt_llm.title, "%s", LLM_NOTE_NAMES[note12 % 12u]);
        lvt_llm.body[0] = 0;
        lvt_llm.show_hint = 0;
    } else {
        lvt_llm.state = LLM_PAGE_ERROR;
        toast_error("LLM BUSY");
    }
}

static void lvt_llm_set_body(const char *t)
{
    cv_strncpy(lvt_llm.body, t ? t : "", sizeof lvt_llm.body - 1u);
    lvt_llm.body[sizeof lvt_llm.body - 1u] = 0;
}

static void lvt_llm_show(void)
{
    const struct llm_data *d = llm_get();

    if (lvt_llm.state == LLM_PAGE_ASKING) {
        if (d->valid) {
            lvt_llm.state = LLM_PAGE_DONE;
            toast_clear();
            lvt_llm_set_body(d->text);
        } else if (d->error) {
            lvt_llm.state = LLM_PAGE_ERROR;
            toast_error("NO REPLY");
            lvt_llm_set_body("check WiFi or API key");
        }
    }
}

/* greedy word wrap of `t` into rows of at most `w` px; returns the end of the row
 * starting at t in *len (bytes) and the start of the next row */
static const char *lvt_llm_row(const char *t, int32_t w, char *out, uint32_t n)
{
    uint32_t len = 0, brk = 0;
    while (t[len] && len + 1u < n) {
        out[len] = t[len];
        out[len + 1u] = 0;
        if (cv_text_width(&cv_font_14, out) > w)
            break;
        if (t[len] == ' ') brk = len;
        len++;
    }
    if (t[len] && brk) len = brk;
    else if (t[len] && !len) len = 1;
    memcpy(out, t, len);
    out[len] = 0;
    t += len;
    while (*t == ' ') t++;
    return t;
}

static void lvt_llm_draw(void)
{
    uint32_t s, r;
    char rows[6][40];
    const char *t = lvt_llm.body;
    uint32_t nrows = 0;
    while (*t && nrows < 6u)
        t = lvt_llm_row(t, (int32_t)CV_W - 24, rows[nrows++], sizeof rows[0]);

    for (s = 0; s < 8u; s++) {
        int32_t oy = -(int32_t)(s * CV_STRIP_H);
        cv_begin(CV_W, CV_STRIP_H, lvt_pal.bg);
        cv_text_aligned(0, oy + 24, (int32_t)CV_W, &cv_font_20, lvt_pal.text, lvt_pal.bg,
                        lvt_llm.title, CV_ALIGN_CENTER);
        for (r = 0; r < nrows; r++)
            cv_text_aligned(12, oy + 60 + (int32_t)r * 18, (int32_t)CV_W - 24, &cv_font_14,
                            lvt_pal.text, lvt_pal.bg, rows[r], CV_ALIGN_CENTER);
        if (lvt_llm.show_hint)
            cv_text_aligned(0, oy + 90, (int32_t)CV_W, &cv_font_10, lvt_pal.dim, lvt_pal.bg,
                            "press a key", CV_ALIGN_CENTER);
        cv_blit(0, LVT_BODY_Y + s * CV_STRIP_H);
        cv_swap_buf();
    }
}

static void lvt_llm_enter(void)
{
    home_data_t hd;

    net_need();
    lvt_llm.state = LLM_PAGE_IDLE;
    lvt_llm.title[0] = 0;
    lvt_llm.body[0] = 0;
    lvt_llm.show_hint = 1;

    /* if the user already has a root note, show it as the starting hint */
    home_read(&hd);
    lvt_llm.last_note = hd.root;
    lvt_footer("", "LLM", "");
}

static void lvt_llm_leave(void)
{
    net_release();
}

static int lvt_llm_key(uint32_t note, uint32_t vel)
{
    if (!vel) return 0;
    lvt_llm_ask((uint8_t)(note % 12u));
    return 1;
}

static int lvt_llm_button(uint32_t id, uint32_t down)
{
    if (!down && id == BTN_PLAY) {
        lvt_llm_ask(lvt_llm.last_note);
        return 1;
    }
    return 0;
}

static const modd_page_t PAGE_LLM = {
    .name   = "LLM",
    .title  = "Song Finder",
    .view   = VIEW_CONN,
    .flags  = PAGEF_SYSTEM,
    .enter  = lvt_llm_enter,
    .leave  = lvt_llm_leave,
    .status = lvt_llm_show,
    .draw   = lvt_llm_draw,
    .key    = lvt_llm_key,
    .button = lvt_llm_button,
    .help_text =
        "KEY     Ask for a song\n"
        "PLAY    Retry last key",
};
