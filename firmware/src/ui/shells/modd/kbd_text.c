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
    lv_obj_t *piano;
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

static void kbd_piano_draw(lv_event_t *e)
{
    lv_layer_t *layer = lv_event_get_layer(e);
    lv_obj_t *obj = lv_event_get_target(e);
    lv_area_t a;
    lv_obj_get_coords(obj, &a);
    int32_t ox = a.x1, oy = a.y1;
    uint32_t pos, wi, bi;
    char c[2] = {0, 0};

    lv_draw_rect_dsc_t rdsc;
    lv_draw_label_dsc_t ldsc;
    lv_draw_rect_dsc_init(&rdsc);
    lv_draw_label_dsc_init(&ldsc);
    ldsc.font = &lv_font_montserrat_10;
    ldsc.text = c;

    /* white keys */
    rdsc.radius = 2;
    rdsc.border_width = 1;
    rdsc.border_color = lvt_pal.line;
    rdsc.border_opa = LV_OPA_COVER;
    wi = 0;
    for (pos = 0; pos < KBD_N_KEYS; pos++) {
        if (kbd_is_black(pos)) continue;
        rdsc.bg_color = ((int32_t)pos == kbd.pressed) ? lvt_pal.primary : lvt_pal.surf;
        rdsc.bg_opa = LV_OPA_COVER;
        a.x1 = ox + (int32_t)(wi * KBD_WK_STEP);
        a.y1 = oy;
        a.x2 = a.x1 + KBD_WK_W - 1;
        a.y2 = oy + KBD_WK_H - 1;
        lv_draw_rect(layer, &rdsc, &a);
        c[0] = KBD_MAPS[kbd.layer][pos];
        ldsc.color = ((int32_t)pos == kbd.pressed) ? lvt_pal.surf : lvt_pal.text;
        ldsc.align = LV_TEXT_ALIGN_CENTER;
        a.y1 = oy + KBD_WK_H - 14;
        lv_draw_label(layer, &ldsc, &a);
        wi++;
    }

    /* black keys */
    rdsc.radius = 1;
    rdsc.border_width = 0;
    bi = 0;
    for (pos = 0; pos < KBD_N_KEYS; pos++) {
        if (!kbd_is_black(pos)) continue;
        rdsc.bg_color = ((int32_t)pos == kbd.pressed) ? lvt_pal.primary : lv_color_hex(0x222222);
        rdsc.bg_opa = LV_OPA_COVER;
        a.x1 = ox + (int32_t)KBD_BLK_X[bi];
        a.y1 = oy;
        a.x2 = a.x1 + KBD_BK_W - 1;
        a.y2 = oy + KBD_BK_H - 1;
        lv_draw_rect(layer, &rdsc, &a);
        c[0] = KBD_MAPS[kbd.layer][pos];
        ldsc.color = ((int32_t)pos == kbd.pressed) ? lvt_pal.surf : lv_color_hex(0xFFFFFF);
        ldsc.align = LV_TEXT_ALIGN_CENTER;
        a.y1 = oy + KBD_BK_H - 12;
        lv_draw_label(layer, &ldsc, &a);
        bi++;
    }
}

static void kbd_keys_sync(void)
{
    if (kbd.piano) lv_obj_invalidate(kbd.piano);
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

/* Build the modal overlay on the active screen.
 * LV_OBJ_FLAG_FLOATING keeps it out of the page's flex layout.
 * Placing on the active screen (not lv_layer_top) avoids PARTIAL-mode
 * compositing artefacts — the cover check sees the overlay as the topmost
 * opaque object and renders only it.  Deleted in kbd_close(). */
static void kbd_build_overlay(void)
{
    lv_obj_t *panel, *row, *text_box;

    kbd.overlay = lv_obj_create(lv_screen_active());
    lv_obj_set_floating(kbd.overlay, true);
    lv_obj_set_size(kbd.overlay, 240, 240);
    lv_obj_set_pos(kbd.overlay, 0, 0);
    lv_obj_set_style_radius(kbd.overlay, 0, 0);
    lv_obj_set_style_border_width(kbd.overlay, 0, 0);
    lv_obj_set_style_pad_all(kbd.overlay, 0, 0);
    lv_obj_set_style_bg_color(kbd.overlay, lvt_pal.bg, 0);
    lv_obj_set_style_bg_opa(kbd.overlay, LV_OPA_COVER, 0);
    lv_obj_set_scrollable(kbd.overlay, false);

    /* centered panel */
    panel = lv_obj_create(kbd.overlay);
    lv_obj_remove_style_all(panel);
    lv_obj_add_style(panel, &lvt_st_panel, 0);
    lv_obj_set_size(panel, 230, 210);
    lv_obj_align(panel, LV_ALIGN_CENTER, 0, 0);
    lv_obj_set_flex_flow(panel, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(panel, 3, 0);
    lv_obj_set_scrollable(panel, false);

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
    lv_obj_set_scrollable(text_box, false);
    kbd.text_lbl = lv_label_create(text_box);
    lv_label_set_text_static(kbd.text_lbl, "|");
    lv_obj_set_style_text_color(kbd.text_lbl, lvt_pal.text, 0);
    lv_obj_set_width(kbd.text_lbl, 206);
    lv_label_set_long_mode(kbd.text_lbl, LV_LABEL_LONG_CLIP);

    /* layer pills row: ALGO label + four layer pills */
    row = lvt_box(panel, LV_FLEX_FLOW_ROW);
    lv_obj_set_height(row, 16);
    lv_obj_set_style_pad_column(row, 3, 0);
    {
        lv_obj_t *hint = lv_label_create(row);
        lv_label_set_text_static(hint, "ALGO");
        lv_obj_add_style(hint, &lvt_st_small, 0);
        lv_obj_add_style(hint, &lvt_st_dim, 0);
        lv_obj_set_style_pad_ver(hint, 2, 0);

        lv_obj_t *br_l = lv_label_create(row);
        lv_label_set_text_static(br_l, "[");
        lv_obj_add_style(br_l, &lvt_st_small, 0);
        lv_obj_add_style(br_l, &lvt_st_dim, 0);
        lv_obj_set_style_pad_ver(br_l, 2, 0);
        lv_obj_set_style_pad_right(br_l, 0, 0);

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

        lv_obj_t *br_r = lv_label_create(row);
        lv_label_set_text_static(br_r, "]");
        lv_obj_add_style(br_r, &lvt_st_small, 0);
        lv_obj_add_style(br_r, &lvt_st_dim, 0);
        lv_obj_set_style_pad_ver(br_r, 2, 0);
        lv_obj_set_style_pad_left(br_r, 0, 0);
    }

#ifdef CONFIG_KBD_PIANO
    kbd.piano = lv_obj_create(panel);
    lv_obj_remove_style_all(kbd.piano);
    lv_obj_set_size(kbd.piano, KBD_PIANO_W, KBD_PIANO_H);
    lv_obj_add_event_cb(kbd.piano, kbd_piano_draw, LV_EVENT_DRAW_MAIN, NULL);
    kbd.pressed = -1;
#endif

    /* help: OCT- Cancel | OCT+ Save */
    {
        lv_obj_t *help = lvt_box(panel, LV_FLEX_FLOW_ROW);
        lv_obj_set_height(help, 14);
        lv_obj_set_style_pad_column(help, 0, 0);
        lv_obj_t *cl = lv_label_create(help);
        lv_label_set_text_static(cl, "OCT- Cancel");
        lv_obj_add_style(cl, &lvt_st_small, 0);
        lv_obj_add_style(cl, &lvt_st_dim, 0);
        lv_obj_set_flex_grow(cl, 1);
        lv_obj_t *sl = lv_label_create(help);
        lv_label_set_text_static(sl, "OCT+ Save");
        lv_obj_add_style(sl, &lvt_st_small, 0);
        lv_obj_add_style(sl, &lvt_st_dim, 0);
        lv_obj_set_style_text_align(sl, LV_TEXT_ALIGN_RIGHT, 0);
    }

    lv_obj_update_layout(kbd.overlay);
}

/* ---------------------------------------------------------------- modal callbacks --- */

static void kbd_open(void)
{
    if (!kbd.overlay)
        kbd_build_overlay();
    lv_label_set_text_static(kbd.title_lbl, kbd.title ? kbd.title : "KEYBOARD");
    kbd_ta_sync();
    kbd_layer_sync();
#ifdef CONFIG_KBD_PIANO
    kbd_keys_sync();
#endif
}

static void kbd_close(void)
{
    if (kbd.overlay) {
        lv_obj_delete(kbd.overlay);
        kbd.overlay = NULL;
    }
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
            int32_t n = -clicks;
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
        kbd_keys_sync();
        nav_dirty = 1;
        return 1;
    }
    {
        uint32_t pos = note - 53u;
        kbd_insert(KBD_MAPS[kbd.layer][pos]);
        kbd.pressed = (int32_t)pos;
        kbd_keys_sync();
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
