// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Dmitry Kireev (@DimmKirr)
/* DEMO: the widget showcase, FX held twice opens it (VIEW_CONN, after WX).
 *
 *   CARDS   the palette's tones as swatches; cards: frame, screen, K1, the last note
 *   LIST    16 rows with a bar each, K1 selects, the list scrolls to it
 *   GRAPH   16 bars moving
 *   TEXT    the type sizes, left / centre / right, three buttons
 *   EDIT    an inline text editor: K1 moves the cursor, K2 changes the character
 *   MODALS  three dialog types, K1 picks one, a mock dialog shows it
 *   TOAST   K1 raises the six toast states (modd_toast.h), shown over the footer
 *
 * SELECT changes the screen, past the first or last the page; K1-K4
 * set 0..99 where a screen has no use for them; a note key shows on CARDS.
 * Drawn by the canvas renderer: cards, then the screen's body in 6 strips. */
#ifdef CONFIG_PAGE_DEMO

#define MDEMO_SCREENS 8u
#define MDEMO_LIST_N  16u
#define MDEMO_BARS    16u
#define MDEMO_MODAL_N 3u
#define MDEMO_TOAST_N 6u
#define MDEMO_TEXT_MAX 31u

static const char *const MDEMO_NAMES[MDEMO_SCREENS] = {
    "CARDS", "LIST", "GRAPH", "TEXT", "EDIT", "MODALS", "TOAST", "KEYBOARD"
};

static const char *const MDEMO_LIST[MDEMO_LIST_N] = {
    "Oscillator", "Filter", "Envelope", "LFO",
    "Reverb", "Delay", "Chorus", "Distortion",
    "Sequencer", "Arpeggiator", "Mixer", "Compressor",
    "Phaser", "Flanger", "EQ", "Limiter"
};

static const char *const MDEMO_MODAL_NAMES[MDEMO_MODAL_N] = { "YES / NO", "OK Info", "Text Input" };

static const char *const MDEMO_TOAST_MSGS[MDEMO_TOAST_N] = {
    "(clear)", "Scanning WiFi", "Connecting WiFi", "Acquiring IP", "Fetching weather", "WiFi disconnected"
};
static const uint8_t MDEMO_TOAST_KIND[MDEMO_TOAST_N] = {
    TOAST_NONE, TOAST_STATUS, TOAST_STATUS, TOAST_STATUS, TOAST_STATUS, TOAST_ERROR
};

static char mdemo_text[MDEMO_TEXT_MAX + 1u] = "Hello FM-1!";

static struct {
    uint8_t  screen, val[4], last_note, last_vel, edit_cursor, modal_sel, dirty;
    uint32_t frame, tick_ms;
    char     info[24];
} mdemo;

/* KEYBOARD screen: OCT+ opens the piano-key text modal to edit mdemo_text */
static void mdemo_kbd_done(const char *buf, uint8_t confirmed)
{
    if (confirmed) {
        uint32_t i = 0;
        while (buf[i] && i < MDEMO_TEXT_MAX) { mdemo_text[i] = buf[i]; i++; }
        mdemo_text[i] = 0;
    }
    mdemo.dirty = 1;
}

/* ------------------------------------------------------------- updates --- */
static void mdemo_num(char *b, uint32_t v) { cv_snprintf(b, 8, "%u", (unsigned)v); }

/* what changes on the screen: on input (dirty), and every 50 ms where something moves */
static void mdemo_show(void)
{
    char a[8], b[8], c[8];
    switch (mdemo.screen) {
    case 0:
        mdemo_num(a, mdemo.frame & 0x7FFFu);
        cv_snprintf(b, sizeof b, "%u/%u", (unsigned)mdemo.screen, (unsigned)(MDEMO_SCREENS - 1u));
        mdemo_num(c, mdemo.val[0]);
        lvt_card_set(0, "FRA", a, "", lvt_pal.primary, (int32_t)(mdemo.frame % 1000u));
        lvt_card_set(1, "SCR", b, "", lvt_pal.accent, (int32_t)mdemo.screen * 200);
        lvt_card_set(2, "K1", c, "", lvt_pal.mid, (int32_t)mdemo.val[0] * 100);
        mdemo_num(a, mdemo.last_note);
        lvt_card_set(3, "NOTE", a, "", mdemo.last_vel ? lvt_pal.primary : lvt_pal.dim,
                     mdemo.last_vel ? (int32_t)mdemo.last_vel * 8 : -1);
        break;
    case 1:
        mdemo_num(a, MDEMO_LIST_N);
        mdemo_num(b, mdemo.val[0]);
        lvt_card_set(0, "ITM", a, "", lvt_pal.mid, -1);
        lvt_card_set(1, "SEL", b, "", lvt_pal.primary, (int32_t)(mdemo.val[0] * 1000u / MDEMO_LIST_N));
        lvt_card_set(2, "", "", "", lvt_pal.dim, -1);
        lvt_card_set(3, "", "", "", lvt_pal.dim, -1);
        break;
    case 2:
        lvt_card_set(0, "BARS", "16", "", lvt_pal.mid, -1);
        lvt_card_set(1, "FRM", "", "", lvt_pal.dim, (int32_t)(mdemo.frame % 1000u));
        lvt_card_set(2, "ANIM", "ON", "", lvt_pal.primary, -1);
        lvt_card_set(3, "STL", "BAR", "", lvt_pal.dim, -1);
        break;
    case 3:
        lvt_card_set(0, "S", "10", "", lvt_pal.mid, -1);
        lvt_card_set(1, "M", "14", "", lvt_pal.mid, -1);
        lvt_card_set(2, "L", "20", "", lvt_pal.mid, -1);
        lvt_card_set(3, "SYM", "*", "", lvt_pal.dim, -1);
        break;
    case 4: {
        uint32_t tl = strlen(mdemo_text);
        uint8_t ch = mdemo.edit_cursor < tl ? (uint8_t)mdemo_text[mdemo.edit_cursor] : 0;
        mdemo_num(a, tl);
        mdemo_num(b, mdemo.edit_cursor);
        lvt_card_set(0, "EDIT", "TXT", "", lvt_pal.primary, -1);
        lvt_card_set(1, "LEN", a, "", lvt_pal.mid, (int32_t)(tl * 1000u / MDEMO_TEXT_MAX));
        lvt_card_set(2, "CUR", b, "", lvt_pal.accent, (int32_t)(mdemo.edit_cursor * 1000u / MDEMO_TEXT_MAX));
        lvt_card_set(3, "MAX", "31", "", lvt_pal.dim, -1);
        if (ch >= 32u && ch < 127u)
            cv_snprintf(mdemo.info, sizeof mdemo.info, "char: '%c' (%03u)", ch, (unsigned)ch);
        else
            cv_snprintf(mdemo.info, sizeof mdemo.info, "char: (end)");
        break;
    }
    case 5:
        mdemo_num(a, mdemo.modal_sel + 1u);
        lvt_card_set(0, "MDL", "3", "", lvt_pal.mid, -1);
        lvt_card_set(1, "SEL", a, "", lvt_pal.primary, (int32_t)(mdemo.modal_sel + 1u) * 333);
        lvt_card_set(2, "", "", "", lvt_pal.dim, -1);
        lvt_card_set(3, "STL", "MOCK", "", lvt_pal.accent, -1);
        break;
    case 6: {
        uint8_t k = MDEMO_TOAST_KIND[mdemo.val[0]];
        mdemo_num(a, mdemo.val[0]);
        lvt_card_set(0, "TST", a, "", lvt_pal.primary, (int32_t)mdemo.val[0] * 200);
        lvt_card_set(1, "KIND", mdemo.val[0] == 0 ? "CLR" : k == TOAST_STATUS ? "STS" : "ERR", "",
                     mdemo.val[0] == 0 ? lvt_pal.dim : k == TOAST_STATUS ? lvt_pal.primary : lvt_pal.rec, -1);
        lvt_card_set(2, "", "", "", lvt_pal.dim, -1);
        lvt_card_set(3, "", "", "", lvt_pal.dim, -1);
        break;
    }
    default: {
        uint32_t tl = strlen(mdemo_text);
        mdemo_num(a, tl);
        lvt_card_set(0, "KBD", "TXT", "", lvt_pal.primary, -1);
        lvt_card_set(1, "LEN", a, "", lvt_pal.mid, (int32_t)(tl * 1000u / MDEMO_TEXT_MAX));
        lvt_card_set(2, "", "", "", lvt_pal.dim, -1);
        lvt_card_set(3, "", "", "", lvt_pal.dim, -1);
        break;
    }
    }
    mdemo.dirty = 0;
}

/* ---------------------------------------------------------------- draw --- */
/* y is the row's top in the body below the cards; oy shifts it into the strip */
static void mdemo_list_row(int32_t y, const char *num, const char *name, int32_t bar, int sel)
{
    uint16_t bg = sel ? cv_mix(lvt_pal.surf, lvt_pal.text, UI_RAISE_PCT) : lvt_pal.bg;
    if (sel)
        cv_rrect(2, y, (int32_t)CV_W - 4, 18, 3, bg, lvt_pal.bg);
    if (num)
        cv_text_draw(8, y + 4, &cv_font_10, lvt_pal.dim, bg, num);
    cv_text_draw(num ? 30 : 8, y + 2, &cv_font_14, lvt_pal.text, bg, name);
    if (bar)
        cv_rrect((int32_t)CV_W - 12 - bar, y + 5, bar, 8, 2, lvt_pal.mid, bg);
}

static void mdemo_button_draw(int32_t x, int32_t y, const char *t, uint16_t bg, uint16_t fg)
{
    cv_rrect(x, y, 64, 18, 4, bg, lvt_pal.bg);
    cv_text_aligned(x, y + 4, 64, &cv_font_10, fg, bg, t, CV_ALIGN_CENTER);
}

static void mdemo_screen_draw(int32_t oy)
{
    uint32_t i;
    switch (mdemo.screen) {
    case 0: {
        const char *nm[10] = { "BG", "TEXT", "SURF", "MID", "THEME", "DIM", "ACC", "LINE", "RAISE", "INK" };
        uint16_t c[10];
        c[0] = lvt_pal.bg;  c[1] = lvt_pal.text; c[2] = lvt_pal.surf; c[3] = lvt_pal.mid;
        c[4] = lvt_pal.primary; c[5] = lvt_pal.dim; c[6] = lvt_pal.accent; c[7] = lvt_pal.line;
        c[8] = cv_mix(lvt_pal.surf, lvt_pal.text, UI_RAISE_PCT); c[9] = lvt_pal.bg;
        for (i = 0; i < 10u; i++) {
            int32_t x = 8 + (int32_t)(i % 2u) * 116, y = oy + 6 + (int32_t)(i / 2u) * 20;
            cv_rect(x, y, 24, 12, c[i]);
            cv_frame(x, y, 24, 12, lvt_pal.line);
            cv_text_draw(x + 30, y + 1, &cv_font_10, lvt_pal.mid, lvt_pal.bg, nm[i]);
        }
        break;
    }
    case 1: {
        int32_t top = (int32_t)mdemo.val[0] - 4;
        static const char *const NUM[MDEMO_LIST_N] = {
            " 0", " 1", " 2", " 3", " 4", " 5", " 6", " 7", " 8", " 9", "10", "11", "12", "13", "14", "15"
        };
        if (top < 0) top = 0;
        if (top > (int32_t)MDEMO_LIST_N - 8) top = (int32_t)MDEMO_LIST_N - 8;
        for (i = 0; i < 8u; i++) {
            uint32_t n = (uint32_t)top + i;
            int32_t bw = (int32_t)(n * 30u / MDEMO_LIST_N);
            mdemo_list_row(oy + (int32_t)i * 18, NUM[n], MDEMO_LIST[n], bw < 2 ? 2 : bw,
                           n == mdemo.val[0]);
        }
        break;
    }
    case 2:
        cv_rect(4, oy + 130, (int32_t)CV_W - 8, 1, lvt_pal.line);
        for (i = 0; i < MDEMO_BARS; i++) {
            uint32_t seed = (mdemo.frame / 3u + i * 37u) & 0xFFu;
            int32_t h = (int32_t)seed * 120 / 256;
            if (h < 4) h = 4;
            cv_rrect(8 + (int32_t)i * 14, oy + 130 - h, 11, h, 2,
                     i == (mdemo.frame / 4u) % MDEMO_BARS ? lvt_pal.accent : lvt_pal.primary, lvt_pal.bg);
        }
        break;
    case 3:
        cv_text_draw(8, oy + 6, &cv_font_10, lvt_pal.text, lvt_pal.bg, "S: The quick brown fox");
        cv_text_draw(8, oy + 24, &cv_font_14, lvt_pal.text, lvt_pal.bg, "M: ABCDEFGH");
        cv_text_draw(8, oy + 46, &cv_font_20, lvt_pal.text, lvt_pal.bg, "L: 12345");
        cv_text_aligned(8, oy + 78, (int32_t)CV_W - 16, &cv_font_10, lvt_pal.mid, lvt_pal.bg, "LEFT", CV_ALIGN_LEFT);
        cv_text_aligned(8, oy + 78, (int32_t)CV_W - 16, &cv_font_10, lvt_pal.primary, lvt_pal.bg, "CENTER", CV_ALIGN_CENTER);
        cv_text_aligned(8, oy + 78, (int32_t)CV_W - 16, &cv_font_10, lvt_pal.accent, lvt_pal.bg, "RIGHT", CV_ALIGN_RIGHT);
        mdemo_button_draw(8, oy + 100, "CANCEL", lvt_pal.surf, lvt_pal.text);
        mdemo_button_draw(88, oy + 100, "OK", lvt_pal.primary, lvt_pal.bg);
        mdemo_button_draw(168, oy + 100, "DELETE", lvt_pal.accent, lvt_pal.bg);
        break;
    case 4: {
        char pre[MDEMO_TEXT_MAX + 1u];
        int32_t cx;
        cv_text_draw(8, oy + 4, &cv_font_10, lvt_pal.dim, lvt_pal.bg, "INLINE TEXT EDITOR");
        cv_text_draw(8, oy + 18, &cv_font_10, lvt_pal.dim, lvt_pal.bg, "K1: cursor  K2: character");
        cv_rrect(8, oy + 34, (int32_t)CV_W - 16, 28, 4, lvt_pal.surf, lvt_pal.bg);
        cv_text_draw(14, oy + 40, &cv_font_14, lvt_pal.text, lvt_pal.surf, mdemo_text);
        memcpy(pre, mdemo_text, mdemo.edit_cursor <= strlen(mdemo_text) ? mdemo.edit_cursor : strlen(mdemo_text));
        pre[mdemo.edit_cursor <= strlen(mdemo_text) ? mdemo.edit_cursor : strlen(mdemo_text)] = 0;
        cx = 14 + cv_text_width(&cv_font_14, pre);
        if ((mdemo.frame / 8u) & 1u)
            cv_rect(cx, oy + 56, 8, 2, lvt_pal.accent);
        cv_text_draw(8, oy + 70, &cv_font_10, lvt_pal.mid, lvt_pal.bg, mdemo.info);
        cv_text_draw(8, oy + 84, &cv_font_10, lvt_pal.dim, lvt_pal.bg, "Turn K2 to change char value");
        break;
    }
    case 5: {
        static const char *const NUM[MDEMO_MODAL_N] = { "1.", "2.", "3." };
        int32_t dy = oy + 62;
        uint16_t pc = lvt_pal.primary;
        cv_text_draw(8, oy + 2, &cv_font_10, lvt_pal.dim, lvt_pal.bg, "MODAL TYPES (K1 to select)");
        for (i = 0; i < MDEMO_MODAL_N; i++)
            mdemo_list_row(oy + 16 + (int32_t)i * 18, NUM[i], MDEMO_MODAL_NAMES[i], 0, i == mdemo.modal_sel);
        /* the mock dialog */
        cv_rect(20, dy, (int32_t)CV_W - 40, 76, lvt_pal.surf);
        cv_frame(20, dy, (int32_t)CV_W - 40, 76, lvt_pal.line);
        cv_rect(21, dy + 1, (int32_t)CV_W - 42, 16, pc);
        cv_text_aligned(21, dy + 4, (int32_t)CV_W - 42, &cv_font_10, lvt_pal.bg, pc,
                        MDEMO_MODAL_NAMES[mdemo.modal_sel], CV_ALIGN_CENTER);
        if (mdemo.modal_sel == 0) {
            cv_text_aligned(21, dy + 24, (int32_t)CV_W - 42, &cv_font_10, lvt_pal.text, lvt_pal.surf,
                            "Are you sure?", CV_ALIGN_CENTER);
            mdemo_button_draw(36, dy + 46, "YES", lvt_pal.accent, lvt_pal.bg);
            mdemo_button_draw(112, dy + 46, "NO", lvt_pal.dim, lvt_pal.text);
        } else if (mdemo.modal_sel == 1) {
            cv_text_aligned(21, dy + 24, (int32_t)CV_W - 42, &cv_font_10, lvt_pal.text, lvt_pal.surf,
                            "Operation complete.", CV_ALIGN_CENTER);
            mdemo_button_draw(88, dy + 46, "OK", lvt_pal.primary, lvt_pal.bg);
        } else {
            cv_rrect(30, dy + 28, (int32_t)CV_W - 60, 20, 3, lvt_pal.bg, lvt_pal.surf);
            cv_text_draw(36, dy + 33, &cv_font_10, lvt_pal.dim, lvt_pal.bg, "type here...");
        }
        break;
    }
    case 6:
        cv_text_draw(8, oy + 2, &cv_font_10, lvt_pal.dim, lvt_pal.bg, "TOAST NOTIFICATIONS");
        cv_text_draw(8, oy + 14, &cv_font_10, lvt_pal.dim, lvt_pal.bg, "K1: cycle toast states");
        for (i = 0; i < MDEMO_TOAST_N; i++)
            mdemo_list_row(oy + 28 + (int32_t)i * 18, 0, MDEMO_TOAST_MSGS[i], 0, i == mdemo.val[0]);
        break;
    default:
        cv_text_draw(8, oy + 4, &cv_font_10, lvt_pal.dim, lvt_pal.bg, "PIANO KEY TEXT INPUT");
        cv_text_draw(8, oy + 18, &cv_font_10, lvt_pal.dim, lvt_pal.bg, "OCT+ opens keyboard");
        cv_rrect(8, oy + 34, (int32_t)CV_W - 16, 28, 4, lvt_pal.surf, lvt_pal.bg);
        cv_text_draw(14, oy + 40, &cv_font_14, lvt_pal.text, lvt_pal.surf, mdemo_text);
        cv_text_draw(8, oy + 70, &cv_font_10, lvt_pal.mid, lvt_pal.bg, "Press OCT+ to edit");
        break;
    }
}

static void mdemo_draw(void)
{
    uint32_t s;
    lvt_cards_draw();
    for (s = 0; s < 6u; s++) {
        cv_begin(CV_W, CV_STRIP_H, lvt_pal.bg);
        mdemo_screen_draw(-(int32_t)(s * CV_STRIP_H));
        cv_blit(0, LVT_BODY_Y + LVT_CARDS_H + s * CV_STRIP_H);
        cv_swap_buf();
    }
}

static void mdemo_build(void)
{
    lvt_footer("", MDEMO_NAMES[mdemo.screen], "");
    mdemo.dirty = 1;
}

static void mdemo_status(void)
{
    if (fm1_ms - mdemo.tick_ms >= 50u) {    /* the frame count drives what moves */
        mdemo.tick_ms = fm1_ms;
        mdemo.frame++;
        if (mdemo.screen == 0 || mdemo.screen == 2 || mdemo.screen == 4)
            mdemo.dirty = 1;
    }
    if (mdemo.dirty)
        mdemo_show();
}

/* ------------------------------------------------------------- controls --- */
static void mdemo_toast_set(uint32_t idx)
{
    if (idx == 0) { toast_clear(); return; }
    if (MDEMO_TOAST_KIND[idx] == TOAST_STATUS)
        toast_status(MDEMO_TOAST_MSGS[idx]);
    else
        toast_error(MDEMO_TOAST_MSGS[idx]);
}

static int32_t mdemo_clamp(int32_t v, int32_t lo, int32_t hi) { return v < lo ? lo : v > hi ? hi : v; }

static int mdemo_select(int32_t clicks)
{
    int32_t s = (int32_t)mdemo.screen + clicks;
    if (s < 0 || s >= (int32_t)MDEMO_SCREENS) {
        if (clicks)                     /* past the ends: the next page */
            nav_cycle(clicks > 0 ? 1 : -1);
        return 0;
    }
    mdemo.screen = (uint8_t)s;
    mdemo.val[0] = mdemo.val[1] = mdemo.val[2] = mdemo.val[3] = 0;
    mdemo_build();
    return 1;
}

static int mdemo_kn(uint32_t ki, int32_t clicks)
{
    if (mdemo.screen == 1 && ki == 0) {
        mdemo.val[0] = (uint8_t)mdemo_clamp((int32_t)mdemo.val[0] + clicks, 0, MDEMO_LIST_N - 1);
    } else if (mdemo.screen == 4 && ki == 0) {
        mdemo.edit_cursor = (uint8_t)mdemo_clamp((int32_t)mdemo.edit_cursor + clicks, 0,
                                                 (int32_t)strlen(mdemo_text));
    } else if (mdemo.screen == 4 && ki == 1) {
        uint32_t tl = strlen(mdemo_text);
        if (mdemo.edit_cursor < tl)
            mdemo_text[mdemo.edit_cursor] =
                (char)mdemo_clamp((int32_t)mdemo_text[mdemo.edit_cursor] + clicks, 32, 126);
        else if (mdemo.edit_cursor == tl && tl < MDEMO_TEXT_MAX && clicks > 0) {
            mdemo_text[tl] = 'A';
            mdemo_text[tl + 1u] = 0;
        }
    } else if (mdemo.screen == 5 && ki == 0) {
        mdemo.modal_sel = (uint8_t)mdemo_clamp((int32_t)mdemo.modal_sel + clicks, 0, MDEMO_MODAL_N - 1);
    } else if (mdemo.screen == 6 && ki == 0) {
        mdemo.val[0] = (uint8_t)mdemo_clamp((int32_t)mdemo.val[0] + clicks, 0, MDEMO_TOAST_N - 1);
        mdemo_toast_set(mdemo.val[0]);
    } else {
        mdemo.val[ki] = (uint8_t)mdemo_clamp((int32_t)mdemo.val[ki] + clicks, 0, 99);
    }
    mdemo.dirty = 1;
    return 1;
}

static int mdemo_k1(int32_t clicks) { return mdemo_kn(0, clicks); }
static int mdemo_k2(int32_t clicks) { return mdemo_kn(1, clicks); }
static int mdemo_k3(int32_t clicks) { return mdemo_kn(2, clicks); }
static int mdemo_k4(int32_t clicks) { return mdemo_kn(3, clicks); }

static const ctl_slot_t DEMO_CONTROLS[] = {
    { ENC_SELECT, P_COUNT, 0, MDEMO_SCREENS - 1, 1, 0, "SCREEN", mdemo_select },
    { ENC_K1,     P_COUNT, 0, 99, 1, 0, "K1", mdemo_k1 },
    { ENC_K2,     P_COUNT, 0, 99, 1, 0, "K2", mdemo_k2 },
    { ENC_K3,     P_COUNT, 0, 99, 1, 0, "K3", mdemo_k3 },
    { ENC_K4,     P_COUNT, 0, 99, 1, 0, "K4", mdemo_k4 },
};

static int mdemo_btn(uint32_t id, uint32_t down)
{
    if (mdemo.screen == 7 && id == BTN_OCTUP && down) {
        kbd_text_start("DEMO TEXT", mdemo_text, MDEMO_TEXT_MAX, 0, mdemo_kbd_done);
        return 1;
    }
    return 0;
}

static int mdemo_key(uint32_t note, uint32_t vel)
{
    mdemo.last_note = (uint8_t)note;
    mdemo.last_vel = (uint8_t)vel;
    mdemo.dirty = 1;
    return 1;
}

static void mdemo_enter(void)
{
    mdemo.screen = 0;
    mdemo.val[0] = mdemo.val[1] = mdemo.val[2] = mdemo.val[3] = 0;
    mdemo.frame = 0;
    mdemo.last_note = mdemo.last_vel = 0;
    mdemo.edit_cursor = 0;
    mdemo.modal_sel = 0;
    mdemo.info[0] = 0;
    mdemo_build();
    mdemo_show();
}

static const modd_page_t PAGE_DEMO = {
    .name   = "DEMO",
    .title  = "DEMO",
    .view   = VIEW_CONN,
    .flags  = PAGEF_SYSTEM,
    .enter  = mdemo_enter,
    .status = mdemo_status,
    .draw   = mdemo_draw,
    .controls  = DEMO_CONTROLS,
    .ncontrols = 5,
    .button = mdemo_btn,
    .key    = mdemo_key,
    .help_text =
        "SELECT  Next screen\n"
        "K1      Select / cursor\n"
        "K2      Character (EDIT)\n"
        "K1-K4   Values 0-99\n"
        "OCT+    Keyboard (KBD)\n"
        "Keys    Last note (CARDS)",
};

#endif /* CONFIG_PAGE_DEMO */
