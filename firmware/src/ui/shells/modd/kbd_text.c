// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Dmitry Kireev (@DimmKirr)
/* Piano direct-map text input modal (canvas renderer).
 * 27 piano keys = 26 letters + space across 4 layers (abc/ABC/123/!@#).
 * ALGO rotates layers, K1 moves cursor, FX=backspace, OCT+=confirm,
 * OCT-=cancel.  SELECT toggles password mask.
 *
 * Opens as an overlay on top of the current page via nav_modal_open().
 * The caller provides a callback that receives the buffer and a flag
 * (1 = confirmed, 0 = cancelled). */

#define KBD_MAX_LEN   63
#define KBD_N_LAYERS   4
#define KBD_N_KEYS    27

static const char KBD_L_ABC[KBD_N_KEYS] = {
    'a','b','c','d','e','f','g','h','i','j','k','l','m',
    'n','o','p','q','r','s','t','u','v','w','x','y','z',' '
};
static const char KBD_L_CAP[KBD_N_KEYS] = {
    'A','B','C','D','E','F','G','H','I','J','K','L','M',
    'N','O','P','Q','R','S','T','U','V','W','X','Y','Z',' '
};
static const char KBD_L_123[KBD_N_KEYS] = {
    '1','?','2','#','3','$','4',
    '5','%','6','&','7',
    '8','*','9','+','0','=',
    '-','.',',','_','/','@',
    '!','(',' '
};
static const char KBD_L_SYM[KBD_N_KEYS] = {
    '~','^','`','!','|','@','\\',
    ';','#',':','$','\'',
    '"','%','<','&','>','*',
    '{','}','=','[','(',']',
    ')','?',' '
};

static const char *const KBD_MAPS[KBD_N_LAYERS] = {
    KBD_L_ABC, KBD_L_CAP, KBD_L_123, KBD_L_SYM
};
static const char *const KBD_LAYER_NAMES[KBD_N_LAYERS] = {
    "abc", "ABC", "123", "!@#"
};

static struct {
    char     buf[KBD_MAX_LEN + 1];
    uint8_t  len;
    uint8_t  cur;
    uint8_t  layer;
    uint8_t  max_len;
    uint8_t  hide;
    uint8_t  active;
    uint8_t  eat_release;
    const char *title;
    void   (*on_done)(const char *, uint8_t);
#ifdef CONFIG_KBD_PIANO
    int32_t   pressed;
#endif
} kbd;

#ifdef CONFIG_KBD_PIANO
static int kbd_is_black(uint32_t pos)
{
    return (int)((0x54Au >> ((pos + 5u) % 12u)) & 1u);
}

#define KBD_PIANO_W 222
#define KBD_PIANO_H  72
#define KBD_WK_W     13
#define KBD_WK_H     68
#define KBD_WK_STEP  14
#define KBD_BK_W     10
#define KBD_BK_H     40

static const uint8_t KBD_BLK_X[11] = {
    9, 23, 37, 65, 79, 107, 121, 135, 163, 177, 205
};
#endif

/* screen layout (full 240x240 modal) */
#define KBD_TITLE_Y   8
#define KBD_BOX_X     8
#define KBD_BOX_Y    24
#define KBD_BOX_W   224
#define KBD_BOX_H    24
#define KBD_PILL_Y   54
#define KBD_PIANO_X   9
#define KBD_PIANO_Y  76
#define KBD_HELP_Y  (240 - 18)

static void kbd_insert(char ch)
{
    uint8_t i;
    if (kbd.len >= kbd.max_len) return;
    for (i = kbd.len; i > kbd.cur; i--)
        kbd.buf[i] = kbd.buf[i - 1];
    kbd.buf[kbd.cur] = ch;
    kbd.len++;
    kbd.cur++;
    kbd.buf[kbd.len] = 0;
}

static void kbd_backspace(void)
{
    uint8_t i;
    if (kbd.cur == 0) return;
    kbd.cur--;
    for (i = kbd.cur; i < kbd.len - 1u; i++)
        kbd.buf[i] = kbd.buf[i + 1];
    kbd.len--;
    kbd.buf[kbd.len] = 0;
}

#ifdef CONFIG_KBD_PIANO
/* piano drawn into the current strip; oy is the strip's offset (<= 0) */
static void kbd_piano_draw(int32_t ox, int32_t oy)
{
    uint32_t pos, wi = 0, bi = 0;
    char c[2] = {0, 0};

    for (pos = 0; pos < KBD_N_KEYS; pos++) {
        int32_t x, y = oy;
        int hit = ((int32_t)pos == kbd.pressed);
        uint16_t bg = hit ? lvt_pal.primary : lvt_pal.surf;
        if (kbd_is_black(pos)) continue;
        x = ox + (int32_t)(wi * KBD_WK_STEP);
        cv_rrect(x, y, KBD_WK_W, KBD_WK_H, 2, lvt_pal.line, lvt_pal.bg);
        cv_rrect(x + 1, y + 1, KBD_WK_W - 2, KBD_WK_H - 2, 1, bg, lvt_pal.line);
        c[0] = KBD_MAPS[kbd.layer][pos];
        cv_text_aligned(x, y + KBD_WK_H - 14, KBD_WK_W, &cv_font_10,
                        hit ? lvt_pal.surf : lvt_pal.text, bg, c, CV_ALIGN_CENTER);
        wi++;
    }
    for (pos = 0; pos < KBD_N_KEYS; pos++) {
        int32_t x, y = oy;
        int hit = ((int32_t)pos == kbd.pressed);
        uint16_t bg = hit ? lvt_pal.primary : CV_RGB(0x22, 0x22, 0x22);
        if (!kbd_is_black(pos)) continue;
        x = ox + (int32_t)KBD_BLK_X[bi];
        cv_rrect(x, y, KBD_BK_W, KBD_BK_H, 1, bg, lvt_pal.surf);
        c[0] = KBD_MAPS[kbd.layer][pos];
        cv_text_aligned(x, y + KBD_BK_H - 12, KBD_BK_W, &cv_font_10,
                        hit ? lvt_pal.surf : 0xFFFFu, bg, c, CV_ALIGN_CENTER);
        bi++;
    }
}
#endif

/* text with the cursor shown as |, masked when hidden; drops leading
 * characters until it fits the box */
static void kbd_disp_text(char *disp, uint32_t n)
{
    uint8_t i;
    uint32_t d = 0;
    for (i = 0; i < kbd.len && d + 2 < n; i++) {
        if (i == kbd.cur) disp[d++] = '|';
        disp[d++] = kbd.hide ? '*' : kbd.buf[i];
    }
    if (kbd.cur == kbd.len && d + 1 < n) disp[d++] = '|';
    disp[d] = 0;
    while (disp[0] && cv_text_width(&cv_font_14, disp) > KBD_BOX_W - 12) {
        uint32_t k;
        for (k = 0; disp[k]; k++) disp[k] = disp[k + 1];
    }
}

static void kbd_draw_modal(void)
{
    char disp[KBD_MAX_LEN * 2 + 4];
    uint32_t s, li;
    int32_t x;

    kbd_disp_text(disp, sizeof disp);

    for (s = 0; s < CV_H / CV_STRIP_H; s++) {
        int32_t oy = -(int32_t)(s * CV_STRIP_H);
        cv_begin(CV_W, CV_STRIP_H, lvt_pal.bg);

        /* title */
        cv_text_draw(KBD_BOX_X, oy + KBD_TITLE_Y, &cv_font_10, lvt_pal.dim, lvt_pal.bg,
                     kbd.title ? kbd.title : "KEYBOARD");

        /* text box */
        cv_rrect(KBD_BOX_X, oy + KBD_BOX_Y, KBD_BOX_W, KBD_BOX_H, 4, lvt_pal.line, lvt_pal.bg);
        cv_rrect(KBD_BOX_X + 1, oy + KBD_BOX_Y + 1, KBD_BOX_W - 2, KBD_BOX_H - 2, 3,
                 lvt_pal.surf, lvt_pal.line);
        cv_text_draw(KBD_BOX_X + 6, oy + KBD_BOX_Y + 5, &cv_font_14, lvt_pal.text,
                     lvt_pal.surf, disp);

        /* layer pills: ALGO [ abc ABC 123 !@# ] */
        x = KBD_BOX_X;
        x = cv_text_draw(x, oy + KBD_PILL_Y + 3, &cv_font_10, lvt_pal.dim, lvt_pal.bg, "ALGO") + 6;
        x = cv_text_draw(x, oy + KBD_PILL_Y + 3, &cv_font_10, lvt_pal.dim, lvt_pal.bg, "[") + 3;
        for (li = 0; li < KBD_N_LAYERS; li++) {
            int on = (li == kbd.layer);
            int32_t w = cv_text_width(&cv_font_10, KBD_LAYER_NAMES[li]) + 8;
            uint16_t bg = on ? lvt_pal.primary : lvt_pal.bg;
            if (on) cv_rrect(x, oy + KBD_PILL_Y, w, 16, 3, bg, lvt_pal.bg);
            cv_text_draw(x + 4, oy + KBD_PILL_Y + 3, &cv_font_10,
                         on ? lvt_pal.surf : lvt_pal.dim, bg, KBD_LAYER_NAMES[li]);
            x += w + 3;
        }
        cv_text_draw(x, oy + KBD_PILL_Y + 3, &cv_font_10, lvt_pal.dim, lvt_pal.bg, "]");

#ifdef CONFIG_KBD_PIANO
        kbd_piano_draw(KBD_PIANO_X, oy + KBD_PIANO_Y);
#endif

        /* help */
        cv_text_aligned(KBD_BOX_X, oy + KBD_HELP_Y, KBD_BOX_W / 2, &cv_font_10, lvt_pal.dim,
                        lvt_pal.bg, "OCT- Cancel", CV_ALIGN_LEFT);
        cv_text_aligned(KBD_BOX_X + KBD_BOX_W / 2, oy + KBD_HELP_Y, KBD_BOX_W / 2, &cv_font_10,
                        lvt_pal.dim, lvt_pal.bg, "OCT+ Save", CV_ALIGN_RIGHT);

        cv_blit(0, s * CV_STRIP_H);
        cv_swap_buf();
    }
}

static void kbd_open(void)
{
#ifdef CONFIG_KBD_PIANO
    kbd.pressed = -1;
#endif
    kbd.active = 1;
    nav_dirty = 1;
}

static void kbd_close(void)
{
    kbd.active = 0;
}

static int kbd_knob(uint32_t id, int32_t clicks)
{
    switch (id) {
    case ENC_ALGO: {
        int32_t l = (int32_t)kbd.layer + clicks;
        while (l < 0) l += KBD_N_LAYERS;
        kbd.layer = (uint8_t)(l % KBD_N_LAYERS);
        break;
    }
    case ENC_K1: {
        int32_t c = (int32_t)kbd.cur + clicks;
        if (c < 0) c = 0;
        if (c > (int32_t)kbd.len) c = (int32_t)kbd.len;
        kbd.cur = (uint8_t)c;
        break;
    }
    case ENC_K2:
        if (kbd.cur > 0) {
            int32_t ch = (int32_t)(kbd.buf[kbd.cur - 1] - ' ') + clicks;
            while (ch < 0) ch += 95;
            ch %= 95;
            kbd.buf[kbd.cur - 1] = (char)(' ' + ch);
        }
        break;
    case ENC_K3:
        kbd.cur = (clicks < 0) ? 0 : kbd.len;
        break;
    case ENC_K4:
        if (clicks < 0) {
            int32_t n = -clicks;
            while (n-- > 0) kbd_backspace();
        } else {
            kbd.buf[kbd.cur] = 0;
            kbd.len = kbd.cur;
        }
        break;
    case ENC_SELECT:
        kbd.hide = !kbd.hide;
        break;
    default:
        break;
    }
    nav_dirty = 1;
    return 1;
}

static int kbd_button(uint32_t id, uint32_t down)
{
    switch (id) {
    case BTN_OCTUP:
        if (down) return 1;
        if (kbd.eat_release) { kbd.eat_release = 0; return 1; }
        if (kbd.on_done) kbd.on_done(kbd.buf, 1);
        nav_modal_close();
        return 1;
    case BTN_OCTDN:
        if (down) return 1;
        if (kbd.on_done) kbd.on_done(kbd.buf, 0);
        nav_modal_close();
        return 1;
    default:
        return 0;
    }
}

static int kbd_key(uint32_t note, uint32_t vel)
{
#ifdef CONFIG_KBD_PIANO
    if (note < 53u || note > 79u) return 1;
    if (!vel) {
        kbd.pressed = -1;
        nav_dirty = 1;
        return 1;
    }
    {
        uint32_t pos = note - 53u;
        kbd_insert(KBD_MAPS[kbd.layer][pos]);
        kbd.pressed = (int32_t)pos;
    }
    nav_dirty = 1;
    return 1;
#else
    (void)note; (void)vel;
    return 0;
#endif
}

static const modd_modal_t kbd_text_modal = {
    .draw   = kbd_draw_modal,
    .knob   = kbd_knob,
    .button = kbd_button,
    .key    = kbd_key,
    .open   = kbd_open,
    .close  = kbd_close,
};

static void kbd_text_start(const char *title, const char *prefill,
                           uint8_t max_len, uint8_t hide,
                           void (*on_done)(const char *, uint8_t))
{
    kbd.len = 0;
    if (prefill) {
        while (prefill[kbd.len] && kbd.len < max_len) {
            kbd.buf[kbd.len] = prefill[kbd.len];
            kbd.len++;
        }
    }
    kbd.buf[kbd.len] = 0;
    kbd.cur = kbd.len;
    kbd.layer = 0;
    kbd.max_len = max_len > KBD_MAX_LEN ? (uint8_t)KBD_MAX_LEN : max_len;
    kbd.hide = hide;
    kbd.title = title;
    kbd.on_done = on_done;
    kbd.eat_release = 1;
    nav_modal_open(&kbd_text_modal);
}
