// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Dmitry Kireev (@DimmKirr)
/* The list widget: rows from a modd_list_src_t (modd_list.h) with a cursor, a window and a
 * status line under the rows, drawn with the canvas renderer (one 24 px strip per row).
 * FILES shows LIST_UDISK with it, Settings > INSTR shows LIST_INSTR (CONFIG_DOCK).
 *
 *   rows     a window of `vis` entries; the cursor's row on a surf background in the primary
 *            colour; a folder marked "/"; the detail right, in primary (active), mid (info)
 *            or dim
 *   status   the last action's message (primary), else the source's status, "(empty)", or
 *            the bound controls ("+ok  -back"), centred, in dim
 *
 * The page gives it one encoder (enc) and OCT- / OCT+: tapped or held past
 * modd_controls.hold_us they run the source's four action slots.
 *
 * Drawing: the page calls lvt_list_draw() from its draw() callback when lvt_list_poll()
 * returned 1 (or on a full redraw). Rows start at LVT_BODY_Y, the status line follows the
 * last row. No heap allocations. */

#define LVT_LIST_ROWS_MAX 8u            /* LVT_BODY_H / CV_STRIP_H, the status line takes one */
#define LVT_LIST_PAD      6             /* left and right text inset, px */

typedef struct {
    const modd_list_src_t *src;
    uint32_t cursor, top, vis;
    uint8_t  enc, press_id, dirty;
    uint32_t press_us;                  /* an OCT button went down (0: none) */
    const char *msg;                    /* the last action's message, until the next move */
} lvt_list_t;

static void lvt_list_init(lvt_list_t *l, const modd_list_src_t *src, uint8_t enc)
{
    memset(l, 0, sizeof *l);
    l->src = src;
    l->enc = enc;
}

/* `vis` rows and the status line; `parent` and `row_h` are kept for the pages' sake only
 * (a row is one canvas strip, CV_STRIP_H high) */
static void lvt_list_build(lvt_list_t *l, void *parent, uint32_t vis, uint32_t row_h)
{
    uint32_t fit = LVT_BODY_H / CV_STRIP_H - 1u;
    (void)parent;
    (void)row_h;
    if (fit > LVT_LIST_ROWS_MAX) fit = LVT_LIST_ROWS_MAX;
    l->vis = vis < fit ? vis : fit;
    l->dirty = 1;
}

static void lvt_list_clamp(lvt_list_t *l)
{
    uint32_t n = l->src->count();
    if (n == 0) { l->cursor = l->top = 0; return; }
    if (l->cursor >= n) l->cursor = n - 1u;
    if (l->cursor < l->top) l->top = l->cursor;
    if (l->vis && l->cursor >= l->top + l->vis) l->top = l->cursor - l->vis + 1u;
}

static const char *const LVT_LIST_GLYPH[LIST_N_ACTIONS] = {"-", "--", "+", "++"};
static const char *const LVT_LIST_LABEL[LIST_N_ACTIONS] = {"back", 0, "ok", 0};

/* every slot that does something, "glyph label", as ui_list_hints() */
static void lvt_list_hints(const lvt_list_t *l, char *out, uint32_t max)
{
    const modd_list_src_t *s = l->src;
    uint32_t n = 0, a;
    for (a = 0; a < LIST_N_ACTIONS; a++) {
        const modd_list_action_t *act = &s->actions[a];
        const char *g = act->glyph ? act->glyph : LVT_LIST_GLYPH[a];
        const char *t = act->label ? act->label : LVT_LIST_LABEL[a];
        const char *p;
        int bound = act->fn != 0 || (a == LIST_SHORT_PLUS && s->enter) || (a == LIST_SHORT_MINUS && s->up);
        if (!bound || !t) continue;
        if (n && n + 2u < max) { out[n++] = ' '; out[n++] = ' '; }
        for (p = g; *p && n + 1u < max; p++) out[n++] = *p;
        for (p = t; *p && n + 1u < max; p++) out[n++] = *p;
    }
    out[n] = 0;
}

/* `text` cut with ".." until it is at most `w` px wide in `font`; `out` has `max` bytes */
static void lvt_list_fit(char *out, uint32_t max, const char *text, const cv_font_t *font, int w)
{
    uint32_t n = 0;
    while (text[n] && n + 1u < max) { out[n] = text[n]; n++; }
    out[n] = 0;
    if (cv_text_width(font, out) <= w)
        return;
    while (n > 2u) {
        n--;
        out[n] = 0;
        if (n >= 2u) { out[n - 2u] = '.'; out[n - 1u] = '.'; }
        if (cv_text_width(font, out) <= w)
            return;
    }
}

/* one row: strip at row r, entry idx of n */
static void lvt_list_draw_row(const lvt_list_t *l, uint32_t r, uint32_t idx, uint32_t n)
{
    const modd_list_src_t *s = l->src;
    int sel = idx < n && idx == l->cursor;
    uint16_t bg = sel ? lvt_pal.surf : lvt_pal.bg;
    uint16_t fg = sel ? lvt_pal.primary : lvt_pal.text;

    cv_begin(CV_W, CV_STRIP_H, bg);
    if (idx < n) {
        modd_list_entry_t e = {"", "", LIST_FILE};
        char b[72], c[72];
        const char *d;
        int dw = 0, nx;
        uint16_t dc;
        s->entry(idx, &e);
        d = e.detail ? e.detail : "";
        dc = e.kind == LIST_ACTIVE ? lvt_pal.primary
           : e.kind == LIST_INFO   ? lvt_pal.mid : lvt_pal.dim;
        if (*d) {
            dw = cv_text_width(&cv_font_10, d);
            cv_text_aligned(0, 7, CV_W - LVT_LIST_PAD, &cv_font_10, dc, bg, d, CV_ALIGN_RIGHT);
            dw += 6;                    /* gap between name and detail */
        }
        cv_snprintf(b, sizeof b, "%s%s", e.kind == LIST_FOLDER ? "/" : "", e.name ? e.name : "");
        nx = CV_W - 2 * LVT_LIST_PAD - dw;
        lvt_list_fit(c, sizeof c, b, &cv_font_14, nx);
        cv_text_draw(LVT_LIST_PAD, 4, &cv_font_14, fg, bg, c);
    }
    cv_blit(0, LVT_BODY_Y + (int)(r * CV_STRIP_H));
    cv_swap_buf();
}

/* the status line under the rows */
static void lvt_list_draw_status(const lvt_list_t *l, uint32_t n)
{
    const modd_list_src_t *s = l->src;
    const char *st;
    char hints[48];
    st = l->msg ? l->msg : (s->status ? s->status() : 0);
    if (!st && n == 0)
        st = "(empty)";
    if (!st) {
        lvt_list_hints(l, hints, sizeof hints);
        st = hints;
    }
    cv_begin(CV_W, CV_STRIP_H, lvt_pal.bg);
    cv_text_aligned(0, 7, CV_W, &cv_font_10, l->msg ? lvt_pal.primary : lvt_pal.dim,
                    lvt_pal.bg, st, CV_ALIGN_CENTER);
    cv_blit(0, LVT_BODY_Y + (int)(l->vis * CV_STRIP_H));
    cv_swap_buf();
}

/* draw the rows and the status line into the body; call from the page's draw() */
static void lvt_list_draw(lvt_list_t *l)
{
    uint32_t n = l->src->count(), r;
    lvt_list_clamp(l);
    for (r = 0; r < l->vis; r++)
        lvt_list_draw_row(l, r, l->top + r, n);
    lvt_list_draw_status(l, n);
    l->dirty = 0;
}

static void lvt_list_open(lvt_list_t *l)
{
    if (l->src->open) l->src->open();
    l->msg = 0;
    l->dirty = 1;
}

static void lvt_list_close(lvt_list_t *l)
{
    if (l->src->close) l->src->close();
}

/* every frame, from the page's status: follow the source; 1 when the page must call
 * lvt_list_draw() */
static int lvt_list_poll(lvt_list_t *l)
{
    if (l->src->poll && l->src->poll())
        l->dirty = 1;
    return l->dirty;
}

/* the list's encoder moves the cursor; 1 when taken */
static int lvt_list_input(lvt_list_t *l, uint32_t id, int32_t clicks)
{
    uint32_t n;
    int32_t c;
    if (l->enc == ENC_NONE || id != l->enc)
        return 0;
    n = l->src->count();
    c = (int32_t)l->cursor + clicks;
    if (c < 0) c = 0;
    if (n && (uint32_t)c >= n) c = (int32_t)(n - 1u);
    l->cursor = n ? (uint32_t)c : 0;
    l->msg = 0;
    l->dirty = 1;
    return 1;
}

static int lvt_list_up(lvt_list_t *l)            /* OCT-: 1 when the source went up a level */
{
    if (l->src->up && l->src->up() == 0) {
        l->cursor = l->top = 0;
        l->msg = 0;
        l->dirty = 1;
        return 1;
    }
    return 0;
}

/* run slot `a` on the cursor's entry; 0 when nothing is bound (the page may close) */
static int lvt_list_run(lvt_list_t *l, uint32_t a)
{
    const modd_list_src_t *s = l->src;
    const modd_list_action_t *act = &s->actions[a];
    uint32_t n = s->count();
    if (act->fn) {
        if (n == 0) return 1;
        l->msg = act->fn(l->cursor);
        l->dirty = 1;
        return 1;
    }
    if (a == LIST_SHORT_PLUS && s->enter && n) {
        modd_list_entry_t e = {"", "", LIST_FILE};
        s->entry(l->cursor, &e);
        if (e.kind == LIST_FOLDER && s->enter(l->cursor) == 0) {
            l->cursor = l->top = 0;
            l->msg = 0;
            l->dirty = 1;
            return 1;
        }
        return 0;
    }
    if (a == LIST_SHORT_MINUS)
        return lvt_list_up(l);
    return 0;
}

/* OCT- / OCT+ down: remembered; up: the slot by hold time. 1 when taken; 0 on a release
 * nothing was bound to, so the page may close or navigate. */
static int lvt_list_button(lvt_list_t *l, uint32_t id, uint32_t down)
{
    uint32_t held, a;
    if (id != BTN_OCTUP && id != BTN_OCTDN)
        return 0;
    if (down) {
        l->press_us = fm1_micros() ? fm1_micros() : 1u;
        l->press_id = (uint8_t)id;
        return 1;
    }
    if (!l->press_us || l->press_id != id)
        return 0;
    held = fm1_micros() - l->press_us;
    l->press_us = 0;
    a = id == BTN_OCTUP ? LIST_SHORT_PLUS : LIST_SHORT_MINUS;
    if (held > modd_controls.hold_us && l->src->actions[a + 1u].fn)
        a += 1u;                                /* the long slot, when bound */
    return lvt_list_run(l, a);
}
