// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Dmitry Kireev (@DimmKirr)
/* LOG: the firmware's log (modd_log's ring) rendered by the canvas.
 * GLO held opens it and returns (shell.c).
 *
 *   cards    LOG lines logged, FROM the first line shown (and where in the ring), BUF the
 *            ring's lines, LEN a line's bytes
 *   rows     mm:ss.mmm and the line; a line longer than 22 characters wraps once
 *   footer   canvas stats and the longest frame
 *
 * ALGO scrolls; while the view is at the bottom it follows new lines. */

#define LVT_LOG_ROWS 10u
#define LVT_LOG_WRAP 22u

static struct {
    char      ts[LVT_LOG_ROWS][10], msg[LVT_LOG_ROWS][LVT_LOG_WRAP + 2];
    uint32_t  shown;                    /* count and scroll the rows show, in one number */
    uint32_t  last_count, mem_ms;
} lvt_log;

static void lvt_log_set_row(uint32_t row, const char *ts, const char *msg)
{
    cv_strncpy(lvt_log.ts[row], ts, sizeof lvt_log.ts[row] - 1u);
    lvt_log.ts[row][sizeof lvt_log.ts[row] - 1u] = 0;
    cv_strncpy(lvt_log.msg[row], msg, sizeof lvt_log.msg[row] - 1u);
    lvt_log.msg[row][sizeof lvt_log.msg[row] - 1u] = 0;
}

static uint32_t lvt_log_n(void)
{
    return modd_log_count < MODD_LOG_LINES ? modd_log_count : MODD_LOG_LINES;
}

static uint32_t lvt_log_max(void)
{
    uint32_t n = lvt_log_n();
    return n > LVT_LOG_ROWS ? n - LVT_LOG_ROWS : 0;
}

static void lvt_log_show(void)
{
    uint32_t n = lvt_log_n(), row = 0, i, sig;
    char b[16];

    sig = modd_log_count * 64u + modd_log_scroll + ((uint32_t)lvt_pal.trk << 28);
    if (sig == lvt_log.shown)
        return;
    lvt_log.shown = sig;

    cv_snprintf(b, sizeof b, "%u", (unsigned)modd_log_count);
    lvt_card_set(0, "LOG", b, "", lvt_pal.primary, -1);
    cv_snprintf(b, sizeof b, "%u", (unsigned)(n ? modd_log_scroll + 1u : 0u));
    lvt_card_set(1, "FROM", b, "", lvt_pal.accent,
                 lvt_log_max() ? (int32_t)(modd_log_scroll * 1000u / lvt_log_max()) : 0);
    cv_snprintf(b, sizeof b, "%u", (unsigned)MODD_LOG_LINES);
    lvt_card_set(2, "BUF", b, "", lvt_pal.dim, -1);
    cv_snprintf(b, sizeof b, "%u", (unsigned)MODD_LOG_LINE_LEN);
    lvt_card_set(3, "LEN", b, "", lvt_pal.dim, -1);

    for (i = 0; row < LVT_LOG_ROWS && modd_log_scroll + i < n; i++) {
        uint32_t idx = modd_log_scroll + i, ms = modd_log_time(idx);
        const char *line = modd_log_line(idx);
        char first[LVT_LOG_WRAP + 1];
        cv_strncpy(first, line, LVT_LOG_WRAP);
        first[LVT_LOG_WRAP] = 0;
        cv_snprintf(b, sizeof b, "%02u:%02u.%03u", (unsigned)((ms / 60000u) % 100u),
                    (unsigned)((ms / 1000u) % 60u), (unsigned)(ms % 1000u));
        lvt_log_set_row(row, b, first);
        row++;
        if (strlen(line) > LVT_LOG_WRAP && row < LVT_LOG_ROWS) {
            lvt_log_set_row(row, "", line + LVT_LOG_WRAP);
            row++;
        }
    }
    for (; row < LVT_LOG_ROWS; row++)
        lvt_log_set_row(row, "", row == 0 && n == 0 ? "(no log)" : "");
}

static void lvt_log_draw(void)
{
    uint32_t s, r;
    lvt_cards_draw();
    for (s = 0; s < 6u; s++) {
        int32_t oy = -(int32_t)(s * CV_STRIP_H);
        cv_begin(CV_W, CV_STRIP_H, lvt_pal.bg);
        for (r = 0; r < LVT_LOG_ROWS; r++) {
            int32_t y = oy + 3 + (int32_t)r * 14;
            if (y > (int32_t)CV_STRIP_H || y < -14) continue;
            lvt_caption_draw(4, y, lvt_log.ts[r]);
            cv_text_draw(60, y, &cv_font_10, lvt_pal.text, lvt_pal.bg, lvt_log.msg[r]);
        }
        cv_blit(0, LVT_BODY_Y + LVT_CARDS_H + s * CV_STRIP_H);
        cv_swap_buf();
    }
}

static void lvt_log_status(void)
{
    if (modd_log_count != lvt_log.last_count) {
        /* at the bottom (or before the screen filled): follow the new lines */
        uint32_t n_before = lvt_log.last_count < MODD_LOG_LINES ? lvt_log.last_count : MODD_LOG_LINES;
        uint32_t max_before = n_before > LVT_LOG_ROWS ? n_before - LVT_LOG_ROWS : 0;
        if (modd_log_scroll >= max_before)
            modd_log_scroll = lvt_log_max();
        lvt_log.last_count = modd_log_count;
    }
    lvt_log_show();
}

static void lvt_log_enter(void)
{
    modd_log_scroll = lvt_log_max();
    lvt_log.last_count = modd_log_count;
    lvt_log.shown = 0xFFFFFFFFu;
    lvt_footer("", "LOG", "");
    lvt_log_status();
}

static int lvt_log_scroll(int32_t clicks)
{
    int32_t s = (int32_t)modd_log_scroll + clicks;
    if (s < 0) s = 0;
    if ((uint32_t)s > lvt_log_max()) s = (int32_t)lvt_log_max();
    modd_log_scroll = (uint32_t)s;
    return 1;
}

/* max is dynamic (lvt_log_max()); the action clamps it */
static const ctl_slot_t LOG_CONTROLS[] = {
    { ENC_ALGO, P_COUNT, 0, 0, 1, 0, "SCROLL", lvt_log_scroll },
};

static const modd_page_t PAGE_DEBUG = {
    .name   = "LOG",
    .title  = "Log",
    .view   = VIEW_GLO,
    .flags  = PAGEF_SYSTEM,
    .enter  = lvt_log_enter,
    .status = lvt_log_status,
    .draw   = lvt_log_draw,
    .controls  = LOG_CONTROLS,
    .ncontrols = 1,
    .help_text =
        "ALGO    Scroll log",
};
