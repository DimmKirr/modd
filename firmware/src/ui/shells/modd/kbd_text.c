// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Dmitry Kireev (@DimmKirr)
/* Piano direct-map text input modal (LVGL).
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
    uint8_t  eat_release;
    const char *title;
    void   (*on_done)(const char *, uint8_t);
    /* LVGL widgets */
    lv_obj_t *overlay;
    lv_obj_t *text_lbl;
    lv_obj_t *title_lbl;
    lv_obj_t *layer_lbl[KBD_N_LAYERS];
#ifdef CONFIG_KBD_PIANO
    lv_obj_t *key_obj[KBD_N_KEYS];
#endif
} kbd;

#ifdef CONFIG_KBD_PIANO
static int kbd_is_black(uint32_t pos)
{
    return (int)((0x54Au >> ((pos + 5u) % 12u)) & 1u);
}
#endif

/* sync the text label with kbd.buf, showing cursor as | */
static void kbd_ta_sync(void)
{
    char disp[KBD_MAX_LEN * 2 + 4];
    uint8_t i, d = 0;
    for (i = 0; i < kbd.len; i++) {
        if (i == kbd.cur) disp[d++] = '|';
        disp[d++] = kbd.hide ? '*' : kbd.buf[i];
    }
    if (kbd.cur == kbd.len) disp[d++] = '|';
    disp[d] = 0;
    lv_label_set_text(kbd.text_lbl, disp);
}

/* highlight the active layer pill */
static void kbd_layer_sync(void)
{
    uint32_t i;
    for (i = 0; i < KBD_N_LAYERS; i++)
        lv_obj_set_state(kbd.layer_lbl[i], LV_STATE_CHECKED, i == kbd.layer);
}

#ifdef CONFIG_KBD_PIANO
/* relabel the keys for the current layer */
static void kbd_keys_sync(void)
{
    uint32_t i;
    char c[2] = {0, 0};
    for (i = 0; i < KBD_N_KEYS; i++) {
        c[0] = KBD_MAPS[kbd.layer][i];
        lv_label_set_text(lv_obj_get_child(kbd.key_obj[i], 0), c);
    }
}
#endif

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
    kbd_ta_sync();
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
    kbd_ta_sync();
}

/* ---------------------------------------------------------------- LVGL build --- */

/* Build the persistent overlay widget tree on lv_layer_top().
 * Called once from shell_init; shown/hidden on open/close. */
static void kbd_init_overlay(void)
{
    lv_obj_t *top = lv_layer_top();
    lv_obj_t *panel, *row, *text_box;
#ifdef CONFIG_KBD_PIANO
    lv_obj_t *strip;
    uint32_t pos, wi;
#endif

    kbd.overlay = lv_obj_create(top);
    lv_obj_remove_style_all(kbd.overlay);
    lv_obj_set_size(kbd.overlay, 240, 240);
    lv_obj_set_pos(kbd.overlay, 0, 0);
    lv_obj_set_style_bg_color(kbd.overlay, lvt_pal.bg, 0);
    lv_obj_set_style_bg_opa(kbd.overlay, LV_OPA_COVER, 0);
    lv_obj_remove_flag(kbd.overlay, LV_OBJ_FLAG_SCROLLABLE);

    /* centered panel */
    panel = lv_obj_create(kbd.overlay);
    lv_obj_remove_style_all(panel);
    lv_obj_add_style(panel, &lvt_st_panel, 0);
    lv_obj_set_size(panel, 230, 210);
    lv_obj_align(panel, LV_ALIGN_CENTER, 0, 0);
    lv_obj_set_flex_flow(panel, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(panel, 3, 0);
    lv_obj_remove_flag(panel, LV_OBJ_FLAG_SCROLLABLE);

    /* title */
    kbd.title_lbl = lv_label_create(panel);
    lv_label_set_text_static(kbd.title_lbl, "KEYBOARD");
    lv_obj_add_style(kbd.title_lbl, &lvt_st_small, 0);
    lv_obj_add_style(kbd.title_lbl, &lvt_st_dim, 0);

    /* text display (replaces textarea — no internal timers/cursors) */
    text_box = lv_obj_create(panel);
    lv_obj_remove_style_all(text_box);
    lv_obj_set_width(text_box, 214);
    lv_obj_set_height(text_box, LV_SIZE_CONTENT);
    lv_obj_set_style_border_width(text_box, 1, 0);
    lv_obj_set_style_border_color(text_box, lvt_pal.line, 0);
    lv_obj_set_style_bg_color(text_box, lvt_pal.surf, 0);
    lv_obj_set_style_bg_opa(text_box, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(text_box, 4, 0);
    lv_obj_set_style_pad_all(text_box, 4, 0);
    lv_obj_remove_flag(text_box, LV_OBJ_FLAG_SCROLLABLE);
    kbd.text_lbl = lv_label_create(text_box);
    lv_label_set_text_static(kbd.text_lbl, "|");
    lv_obj_set_style_text_color(kbd.text_lbl, lvt_pal.text, 0);
    lv_obj_set_width(kbd.text_lbl, 206);
    lv_label_set_long_mode(kbd.text_lbl, LV_LABEL_LONG_CLIP);

    /* layer pills row */
    row = lvt_box(panel, LV_FLEX_FLOW_ROW);
    lv_obj_set_height(row, 16);
    lv_obj_set_style_pad_column(row, 3, 0);
    {
        uint32_t li;
        for (li = 0; li < KBD_N_LAYERS; li++) {
            lv_obj_t *p = lv_label_create(row);
            lv_label_set_text_static(p, KBD_LAYER_NAMES[li]);
            lv_obj_add_style(p, &lvt_st_small, 0);
            lv_obj_add_style(p, &lvt_st_dim, 0);
            lv_obj_add_style(p, &lvt_st_row_sel, LV_STATE_CHECKED);
            lv_obj_set_style_pad_hor(p, 4, 0);
            lv_obj_set_style_pad_ver(p, 2, 0);
            lv_obj_set_style_radius(p, 3, 0);
            kbd.layer_lbl[li] = p;
        }
    }

#ifdef CONFIG_KBD_PIANO
    /* piano keys strip — white keys in a row, black keys as small overlays */
    strip = lv_obj_create(panel);
    lv_obj_remove_style_all(strip);
    lv_obj_set_size(strip, 222, 72);
    lv_obj_set_style_pad_all(strip, 0, 0);

    wi = 0;
    for (pos = 0; pos < KBD_N_KEYS; pos++) {
        if (kbd_is_black(pos)) continue;
        {
            lv_obj_t *k = lv_obj_create(strip);
            lv_obj_t *lbl;
            char c[2] = {KBD_L_ABC[pos], 0};
            lv_obj_remove_style_all(k);
            lv_obj_set_size(k, 13, 68);
            lv_obj_set_pos(k, (int32_t)(wi * 14u), 0);
            lv_obj_set_style_bg_opa(k, LV_OPA_COVER, 0);
            lv_obj_set_style_bg_color(k, lvt_pal.surf, 0);
            lv_obj_set_style_bg_color(k, lvt_pal.primary, LV_STATE_PRESSED);
            lv_obj_set_style_radius(k, 2, 0);
            lv_obj_set_style_border_width(k, 1, 0);
            lv_obj_set_style_border_color(k, lvt_pal.line, 0);
            lbl = lv_label_create(k);
            lv_label_set_text(lbl, c);
            lv_obj_add_style(lbl, &lvt_st_small, 0);
            lv_obj_align(lbl, LV_ALIGN_BOTTOM_MID, 0, -2);
            kbd.key_obj[pos] = k;
            wi++;
        }
    }

    /* black keys on top */
    {
        static const uint8_t BLK_X[11] = {9, 23, 37, 65, 79, 107, 121, 135, 163, 177, 205};
        uint32_t bi = 0;
        for (pos = 0; pos < KBD_N_KEYS; pos++) {
            if (!kbd_is_black(pos)) continue;
            {
                lv_obj_t *k = lv_obj_create(strip);
                lv_obj_t *lbl;
                char c[2] = {KBD_L_ABC[pos], 0};
                lv_obj_remove_style_all(k);
                lv_obj_set_size(k, 10, 40);
                lv_obj_set_pos(k, (int32_t)BLK_X[bi], 0);
                lv_obj_set_style_bg_opa(k, LV_OPA_COVER, 0);
                lv_obj_set_style_bg_color(k, lv_color_hex(0x222222), 0);
                lv_obj_set_style_bg_color(k, lvt_pal.primary, LV_STATE_PRESSED);
                lv_obj_set_style_radius(k, 1, 0);
                lbl = lv_label_create(k);
                lv_label_set_text(lbl, c);
                lv_obj_add_style(lbl, &lvt_st_small, 0);
                lv_obj_set_style_text_color(lbl, lvt_pal.mid, 0);
                lv_obj_align(lbl, LV_ALIGN_BOTTOM_MID, 0, -1);
                kbd.key_obj[pos] = k;
                bi++;
            }
        }
    }
#endif

    /* start hidden */
    lv_obj_set_hidden(kbd.overlay, true);
}

/* ---------------------------------------------------------------- modal callbacks --- */

static void kbd_open(void)
{
    lv_label_set_text_static(kbd.title_lbl, kbd.title ? kbd.title : "KEYBOARD");
    kbd_ta_sync();
    kbd_layer_sync();
#ifdef CONFIG_KBD_PIANO
    kbd_keys_sync();
#endif
    lv_obj_set_hidden(kbd.overlay, false);
}

static void kbd_close(void)
{
    lv_obj_set_hidden(kbd.overlay, true);
}

static void kbd_draw_modal(void)
{
    /* LVGL redraws on its own; nothing to do here */
}

static int kbd_knob(uint32_t id, int32_t clicks)
{
    switch (id) {
    case ENC_ALGO: {
        int32_t l = (int32_t)kbd.layer + clicks;
        while (l < 0) l += KBD_N_LAYERS;
        kbd.layer = (uint8_t)(l % KBD_N_LAYERS);
        kbd_layer_sync();
#ifdef CONFIG_KBD_PIANO
        kbd_keys_sync();
#endif
        break;
    }
    case ENC_K1: {
        int32_t c = (int32_t)kbd.cur + clicks;
        if (c < 0) c = 0;
        if (c > (int32_t)kbd.len) c = (int32_t)kbd.len;
        kbd.cur = (uint8_t)c;
        kbd_ta_sync();
        break;
    }
    case ENC_K2:
        if (kbd.cur > 0) {
            int32_t ch = (int32_t)(kbd.buf[kbd.cur - 1] - ' ') + clicks;
            while (ch < 0) ch += 95;
            ch %= 95;
            kbd.buf[kbd.cur - 1] = (char)(' ' + ch);
            kbd_ta_sync();
        }
        break;
    case ENC_K3:
        kbd.cur = (clicks < 0) ? 0 : kbd.len;
        kbd_ta_sync();
        break;
    case ENC_K4:
        if (clicks < 0) {
            uint8_t n = kbd.cur > 5u ? 5u : kbd.cur;
            while (n-- > 0) kbd_backspace();
        } else {
            kbd.buf[kbd.cur] = 0;
            kbd.len = kbd.cur;
            kbd_ta_sync();
        }
        break;
    case ENC_SELECT:
        kbd.hide = !kbd.hide;
        kbd_ta_sync();
        break;
    default:
        break;
    }
    nav_dirty = 1;
    return 1;
}

static int kbd_button(uint32_t id, uint32_t down)
{
    if (down) return 1;
    if (kbd.eat_release) { kbd.eat_release = 0; return 1; }
    switch (id) {
    case BTN_OCTUP:
        if (kbd.on_done) kbd.on_done(kbd.buf, 1);
        nav_modal_close();
        return 1;
    case BTN_OCTDN:
        if (kbd.on_done) kbd.on_done(kbd.buf, 0);
        nav_modal_close();
        return 1;
    case BTN_FX:
        kbd_backspace();
        break;
    default:
        break;
    }
    nav_dirty = 1;
    return 1;
}

static int kbd_key(uint32_t note, uint32_t vel)
{
#ifdef CONFIG_KBD_PIANO
    if (!vel) return 1;
    if (note < 53u || note > 79u) return 1;
    {
        uint32_t pos = note - 53u;
        kbd_insert(KBD_MAPS[kbd.layer][pos]);
        lv_obj_add_state(kbd.key_obj[pos], LV_STATE_PRESSED);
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
