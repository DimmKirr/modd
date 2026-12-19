// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Dmitry Kireev (@DimmKirr)
/* Chrome: header, footer, cards, hints, toast — drawn by the canvas renderer.
 *
 *   header  24   page title ............. WiFi bars, E(thernet), disk, page n/m
 *   body   192   the page's .draw() callback renders body strips (8 × 24 px)
 *   footer  24   [OCT- pill]        context        [OCT+ pill]
 *
 *   hints   GLO tap: the page's .help_text over the body, badges over the footer pills
 *   toast   toast_status / toast_error (modd_toast.h) over the footer, 3 s / 5 s
 *
 * Immediate-mode rendering: every draw
 * call renders into the current strip buffer (cv_begin..cv_blit). No styles, no
 * objects, no heap — just pixels. */

#define LVT_HEAD_H  24u
#define LVT_FOOT_H  24u
#define LVT_CARDS_H 48u
#define LVT_BODY_Y  LVT_HEAD_H
#define LVT_BODY_H  (CV_H - LVT_HEAD_H - LVT_FOOT_H)
#define LVT_FOOT_Y  (CV_H - LVT_FOOT_H)

/* ------------------------------------------------------------- data --- */
static uint8_t lvt_has_cards;

static struct {
    char     label[8], value[8], unit[4];
    uint16_t col;
    int32_t  ratio;
} lvt_card[4];

static struct {
    const char *left, *center, *right;
} lvt_foot;

/* ------------------------------------------------------------ helpers --- */
static void lvt_caption_draw(int32_t x, int32_t y, const char *text)
{
    cv_text_draw(x, y, &cv_font_10, lvt_pal.dim, lvt_pal.bg, text);
}

static void lvt_rule_draw(int32_t y)
{
    cv_rect(0, y, (int32_t)CV_W, 1, lvt_pal.line);
}

/* -------------------------------------------------------- page begin --- */
static void lvt_page_begin(void)
{
    uint32_t k;
    lvt_has_cards = 0;
    lvt_foot.left = lvt_foot.center = lvt_foot.right = "";
    for (k = 0; k < 4u; k++) {
        lvt_card[k].label[0] = 0;
        lvt_card[k].value[0] = 0;
        lvt_card[k].unit[0] = 0;
        lvt_card[k].col = lvt_pal.text;
        lvt_card[k].ratio = -1;
    }
}

static void lvt_cards(void) { lvt_has_cards = 1; }
static void lvt_panel(void) { }

/* ------------------------------------------------------------- cards --- */

static void lvt_card_set(uint32_t k, const char *label, const char *value,
                         const char *unit, uint16_t col, int32_t ratio)
{
    if (k >= 4u) return;
    cv_strncpy(lvt_card[k].label, label ? label : "", 7);  lvt_card[k].label[7] = 0;
    cv_strncpy(lvt_card[k].value, value ? value : "", 7);  lvt_card[k].value[7] = 0;
    cv_strncpy(lvt_card[k].unit,  unit  ? unit  : "", 3);  lvt_card[k].unit[3]  = 0;
    lvt_card[k].col   = col;
    lvt_card[k].ratio = ratio;
}

#define LVT_CARD_GAP 3
#define LVT_CARD_PAD 3
#define LVT_CARD_R   4

static void lvt_cards_draw_strip(uint32_t si)
{
    int32_t cw = ((int32_t)CV_W - 4 - LVT_CARD_GAP * 3) / 4;
    int32_t co = si == 0 ? 0 : -(int32_t)CV_STRIP_H;
    uint32_t k;
    cv_begin(CV_W, CV_STRIP_H, lvt_pal.bg);
    for (k = 0; k < 4u; k++) {
        int32_t cx = 2 + (int32_t)k * (cw + LVT_CARD_GAP);
        cv_rrect(cx, co, cw, (int32_t)LVT_CARDS_H, LVT_CARD_R, lvt_pal.surf, lvt_pal.bg);
        if (si == 0) {
            const cv_font_t *vf = strlen(lvt_card[k].value) > 4u ? &cv_font_10 : &cv_font_14;
            int32_t vx;
            cv_text_draw(cx + LVT_CARD_PAD, LVT_CARD_PAD, &cv_font_10,
                         lvt_pal.mid, lvt_pal.surf, lvt_card[k].label);
            vx = cv_text_draw(cx + LVT_CARD_PAD, 14, vf,
                              lvt_card[k].col, lvt_pal.surf, lvt_card[k].value);
            if (lvt_card[k].unit[0])
                cv_text_draw(vx + 2, 14, &cv_font_10, lvt_pal.mid, lvt_pal.surf,
                             lvt_card[k].unit);
        } else {
            if (lvt_card[k].ratio >= 0) {
                int32_t gw = cw - 2 * LVT_CARD_PAD;
                int32_t gy = (int32_t)LVT_CARDS_H - (int32_t)CV_STRIP_H - 4;
                int32_t fw = lvt_card[k].ratio > 1000
                    ? gw : gw * lvt_card[k].ratio / 1000;
                cv_rect(cx + LVT_CARD_PAD, gy, gw, 3, lvt_pal.line);
                if (fw > 0)
                    cv_rect(cx + LVT_CARD_PAD, gy, fw, 3, lvt_card[k].col);
            }
        }
    }
    cv_blit(0, LVT_HEAD_H + si * CV_STRIP_H);
    cv_swap_buf();
}

static void lvt_cards_draw(void)
{
    lvt_cards_draw_strip(0);
    lvt_cards_draw_strip(1);
}

/* ---------------------------------------------------------- body fill --- */
static void lvt_body_fill(uint32_t from_y, uint32_t rows)
{
    while (rows >= CV_STRIP_H) {
        cv_begin(CV_W, CV_STRIP_H, lvt_pal.bg);
        cv_blit(0, from_y);
        cv_swap_buf();
        from_y += CV_STRIP_H;
        rows -= CV_STRIP_H;
    }
}

static void cv_draw_body_default(const modd_page_t *p)
{
    (void)p;
    if (lvt_has_cards)
        lvt_cards_draw();
    lvt_body_fill(LVT_BODY_Y + (lvt_has_cards ? LVT_CARDS_H : 0u),
                  LVT_BODY_H - (lvt_has_cards ? LVT_CARDS_H : 0u));
}

/* ------------------------------------------------------------- header --- */
static struct {
    uint32_t sig;
} lvt_head;

#if defined(CONFIG_WIFI)
static uint32_t lvt_wifi_bars(void)
{
    int st = wifi_get_state();
    if (st == WIFI_STATE_CONNECTED) return 3;
    if (st == WIFI_STATE_WPA || st == WIFI_STATE_ASSOC) return 2;
    if (st == WIFI_STATE_AUTH || st == WIFI_STATE_SCANNING) return 1;
    return 0;
}
#endif

static void lvt_head_poll(void)
{
    uint32_t sig = 0;
#ifdef CONFIG_USB_HOST
    if (udisk_mounted) sig |= 1u;
#endif
#ifdef CONFIG_USB_NET
    if (ecm_is_up()) sig |= net_get_ip() ? 6u : 2u;
#endif
#if defined(CONFIG_WIFI)
    {
        uint32_t wb = lvt_wifi_bars();
        if (wb > 0 || (wifi_get_state() != WIFI_STATE_OFF && sys_settings.wifi_on))
            sig |= 8u | (wb << 4);
    }
#endif
    sig |= (uint32_t)lvt_pal.idx << 8 | (uint32_t)lvt_pal.trk << 16;
    lvt_head.sig = sig;
}

static void cv_draw_header(void)
{
    const modd_page_t *p = nav_active();
    const char *title = p ? (p->title ? p->title : p->name) : "";
    uint32_t sig = lvt_head.sig;
    int32_t rx = (int32_t)CV_W - 4;
    char pos[8];

    if (nav_npage > 1u) {
        cv_snprintf(pos, sizeof pos, "%u/%u",
                    (unsigned)(nav_cur + 1u), (unsigned)nav_npage);
        int32_t pw = cv_text_width(&cv_font_10, pos);
        rx -= pw;
        cv_text_draw(rx, 7, &cv_font_10, lvt_pal.mid, lvt_pal.bg, pos);
        rx -= 4;
    }

#ifdef CONFIG_USB_HOST
    if (sig & 1u) {
        rx -= cv_text_width(&cv_font_10, "D");
        cv_text_draw(rx, 7, &cv_font_10, lvt_pal.text, lvt_pal.bg, "D");
        rx -= 4;
    }
#endif

#ifdef CONFIG_USB_NET
    if (sig & 2u) {
        uint16_t ec = (sig & 4u) ? lvt_pal.text : lvt_pal.dim;
        rx -= cv_text_width(&cv_font_10, "E");
        cv_text_draw(rx, 7, &cv_font_10, ec, lvt_pal.bg, "E");
        rx -= 4;
    }
#endif

#if defined(CONFIG_WIFI)
    if (sig & 8u) {
        uint32_t bars = (sig >> 4) & 3u, bk;
        rx -= 12;
        for (bk = 0; bk < 3u; bk++) {
            int32_t bh = (int32_t)(4u + 3u * bk);
            uint16_t bc = bk < bars
                ? (bars == 3u ? lvt_pal.primary : lvt_pal.mid)
                : lvt_pal.line;
            cv_rect(rx + (int32_t)bk * 4, (int32_t)LVT_HEAD_H - 4 - bh, 3, bh, bc);
        }
        rx -= 4;
    }
#endif

    cv_text_draw(6, 5, &cv_font_14, lvt_pal.text, lvt_pal.bg, title);
    cv_rect(0, (int32_t)LVT_HEAD_H - 1, (int32_t)CV_W, 1, lvt_pal.line);
    (void)rx;
    (void)sig;
}

/* ------------------------------------------------------------- footer --- */
static void lvt_footer(const char *left, const char *center, const char *right)
{
    lvt_foot.left   = left;
    lvt_foot.center = center;
    lvt_foot.right  = right;
}

static void cv_draw_footer(void)
{
    const char *l = lvt_foot.left, *c = lvt_foot.center, *r = lvt_foot.right;
    int32_t lx = 4;
    int32_t rend = (int32_t)CV_W - 4;
    uint16_t pill_bg = cv_mix(lvt_pal.surf, lvt_pal.primary, 18);

    if (l && *l) {
        int32_t pw = cv_text_width(&cv_font_10, l) + 12;
        if (hints_visible) {
            cv_rrect(lx - 1, 3, pw + 2, 18, 5, lvt_pal.accent, lvt_pal.surf);
        }
        cv_rrect(lx, 4, pw, 16, 4, pill_bg, hints_visible ? lvt_pal.accent : lvt_pal.surf);
        cv_text_draw(lx + 6, 6, &cv_font_10, lvt_pal.text, pill_bg, l);
        lx += pw + 4;
    }

    if (r && *r) {
        int32_t pw = cv_text_width(&cv_font_10, r) + 12;
        int32_t rpx = rend - pw;
        if (hints_visible) {
            cv_rrect(rpx - 1, 3, pw + 2, 18, 5, lvt_pal.accent, lvt_pal.surf);
        }
        cv_rrect(rpx, 4, pw, 16, 4, pill_bg, hints_visible ? lvt_pal.accent : lvt_pal.surf);
        cv_text_draw(rpx + 6, 6, &cv_font_10, lvt_pal.text, pill_bg, r);
        rend = rpx - 4;
    }

    if (c && *c) {
        cv_text_aligned(lx, 7, rend - lx, &cv_font_10, lvt_pal.mid, lvt_pal.surf,
                        c, CV_ALIGN_CENTER);
    }
}

/* -------------------------------------------------------------- hints --- */
#define LVT_HINT_LINES 7u
#define LVT_PANEL_X 4
#define LVT_PANEL_W (CV_W - 8u)
#define LVT_PANEL_Y (LVT_HEAD_H + LVT_CARDS_H + 10u)
#define LVT_PANEL_H (LVT_FOOT_Y - LVT_PANEL_Y - 4u)

static void cv_draw_hints(const modd_page_t *p)
{
    char lines[LVT_HINT_LINES][40];
    uint32_t nlines = 0, sy;
    const char *s;
    if (!p || !p->help_text) return;

    s = p->help_text;
    while (nlines < LVT_HINT_LINES && *s) {
        uint32_t n = 0;
        while (*s && *s != '\n' && n < 39u)
            lines[nlines][n++] = *s++;
        lines[nlines][n] = 0;
        if (*s == '\n') s++;
        nlines++;
    }

    for (sy = LVT_PANEL_Y; sy < LVT_FOOT_Y; sy += CV_STRIP_H) {
        uint32_t sh = CV_STRIP_H;
        int32_t off = (int32_t)LVT_PANEL_Y - (int32_t)sy;
        uint32_t i;
        if (sy + sh > LVT_FOOT_Y) sh = LVT_FOOT_Y - sy;
        cv_begin(CV_W, sh, lvt_pal.bg);
        cv_rect(LVT_PANEL_X, off, (int32_t)LVT_PANEL_W, (int32_t)LVT_PANEL_H,
                lvt_pal.bg);
        cv_frame(LVT_PANEL_X, off, (int32_t)LVT_PANEL_W, (int32_t)LVT_PANEL_H,
                 lvt_pal.line);
        cv_text_draw(10, off + 6, &cv_font_10, lvt_pal.dim, lvt_pal.bg, "PAGE CONTROLS");
        cv_rect(10, off + 18, (int32_t)LVT_PANEL_W - 12, 1, lvt_pal.line);
        for (i = 0; i < nlines; i++)
            cv_text_draw(10, off + 22 + (int32_t)i * 14, &cv_font_14,
                         lvt_pal.text, lvt_pal.bg, lines[i]);
        cv_blit(0, sy);
        cv_swap_buf();
    }
}

/* -------------------------------------------------------------- toast --- */
#define TOAST_NONE   0
#define TOAST_STATUS 1
#define TOAST_ERROR  2
#define TOAST_STATUS_MS 3000u
#define TOAST_ERROR_MS  5000u
#define TOAST_DOT_MS    300u

static struct {
    const char *msg;
    uint8_t     kind, dot;
    uint32_t    start_ms, dot_ms;
} toast;

static void toast_status(const char *msg)
{
    if (toast.kind == TOAST_STATUS && toast.msg == msg) return;
    toast.msg = msg;
    toast.kind = TOAST_STATUS;
    toast.start_ms = toast.dot_ms = fm1_ms;
    toast.dot = 0;
}

static void toast_error(const char *msg)
{
    toast.msg = msg;
    toast.kind = TOAST_ERROR;
    toast.start_ms = fm1_ms;
}

static void toast_clear(void) { toast.kind = TOAST_NONE; toast.msg = 0; }
static int  toast_active(void) { return toast.kind != TOAST_NONE; }

static void lvt_toast_tick(void)
{
    if (toast.kind != TOAST_NONE &&
        fm1_ms - toast.start_ms >= (toast.kind == TOAST_ERROR ? TOAST_ERROR_MS : TOAST_STATUS_MS))
        toast_clear();
    if (toast.kind == TOAST_STATUS && fm1_ms - toast.dot_ms >= TOAST_DOT_MS) {
        toast.dot = (uint8_t)((toast.dot + 1u) % 3u);
        toast.dot_ms = fm1_ms;
    }
}

static void cv_draw_toast(void)
{
    uint16_t bg = cv_mix(lvt_pal.surf, lvt_pal.bg, 10);
    int32_t x = 6;
    uint32_t i;

    cv_rect(0, 0, (int32_t)CV_W, (int32_t)LVT_FOOT_H, bg);

    if (toast.kind == TOAST_STATUS) {
        for (i = 0; i < 3u; i++) {
            uint16_t dc = i == toast.dot ? lvt_pal.primary : lvt_pal.dim;
            cv_rrect(x, 8, 7, 7, 3, dc, bg);
            x += 11;
        }
    } else {
        cv_text_draw(x, 5, &cv_font_14, lvt_pal.rec, bg, "!");
        x += cv_text_width(&cv_font_14, "!") + 4;
    }

    cv_text_draw(x, 7, &cv_font_10,
                 toast.kind == TOAST_ERROR ? lvt_pal.text : lvt_pal.mid,
                 bg, toast.msg ? toast.msg : "");
}
