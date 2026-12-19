/* SPDX-License-Identifier: GPL-3.0-only */
/* Copyright (C) 2026 Dmitry Kireev (@DimmKirr) */
/* Brightness: one card, K1 adjusts. */

static uint8_t lvt_brightness = 100;   /* no global param for it yet */

static void lvt_brightness_show(void)
{
    char b[12];
    cv_snprintf(b, sizeof b, "%d", (int)lvt_brightness);
    lvt_card_set(0, "BRT", b, "%", lvt_pal.primary, lvt_brightness * 10);
    lvt_card_set(1, "---", "---", "", lvt_pal.dim, -1);
    lvt_card_set(2, "---", "---", "", lvt_pal.dim, -1);
    lvt_card_set(3, "---", "---", "", lvt_pal.dim, -1);
}

static void lvt_brightness_draw(void)
{
    lvt_cards_draw();
    lvt_body_fill(LVT_BODY_Y + LVT_CARDS_H, LVT_BODY_H - LVT_CARDS_H);
}

static void lvt_brightness_enter(void)
{
    lvt_footer("", "BRIGHTNESS", "");
}

static int lvt_brightness_k1(int32_t clicks)
{
    int32_t v;
    if (!clicks) return 0;
    v = lvt_brightness + clicks * 5;
    if (v < 0) v = 0;
    if (v > 100) v = 100;
    lvt_brightness = (uint8_t)v;
    nav_dirty = 1;
    return 1;
}

static const ctl_slot_t BRIGHTNESS_CONTROLS[] = {
    { ENC_K1, P_COUNT, 0, 100, 5, 0, "BRT", lvt_brightness_k1 },
};

static const modd_page_t PAGE_BRIGHTNESS = {
    .name   = "BRIGHTNESS",
    .title  = "Brightness",
    .view   = VIEW_SETTINGS,
    .flags  = 0,
    .enter  = lvt_brightness_enter,
    .status = lvt_brightness_show,
    .draw = lvt_brightness_draw,
    .controls  = BRIGHTNESS_CONTROLS,
    .ncontrols = 1,
    .help_text = "K1  Brightness",
};
