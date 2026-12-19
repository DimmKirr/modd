/* SPDX-License-Identifier: GPL-3.0-only */
/* Copyright (C) 2026 Dmitry Kireev (@DimmKirr) */
/* LFO: rate, depth, shape and delay as 4 cards.
 * Under CONFIG_AUDIO_FELUCCA_STACK_INCLUDED this page is replaced by a
 * PG_KNOB_CTL entry in page_knob.c that maps upstream P_LRATE / P_LWAVE /
 * P_LPHASE / P_LFADE directly. */
#ifndef CONFIG_AUDIO_FELUCCA_STACK_INCLUDED

static const char *const LFO_SHAPE_NAMES[] = {
    "Sine", "Triangle", "Saw Up", "Saw Down", "Square", "Random"
};
#define LFO_SHAPE_COUNT 6

static char lvt_lfo_shape[16];

static void lvt_lfo_show(void)
{
    lfo_data_t d;
    char b[8];
    uint32_t si;
    lfo_read(&d);

    cv_snprintf(b, sizeof b, "%d", (int)d.rate);
    lvt_card_set(0, "RATE", b, "", lvt_pal.primary, d.rate * 10);
    cv_snprintf(b, sizeof b, "%d", (int)d.depth);
    lvt_card_set(1, "DEPTH", b, "%", lvt_pal.primary, d.depth * 10);
    cv_snprintf(b, sizeof b, "%d", (int)d.shape);
    lvt_card_set(2, "SHAPE", b, "", lvt_pal.primary, -1);
    cv_snprintf(b, sizeof b, "%d", (int)d.delay);
    lvt_card_set(3, "DELAY", b, "", lvt_pal.primary, d.delay * 10);

    si = (uint32_t)d.shape < LFO_SHAPE_COUNT ? (uint32_t)d.shape : 0;
    cv_snprintf(lvt_lfo_shape, sizeof lvt_lfo_shape, "%s", LFO_SHAPE_NAMES[si]);
}

static void lvt_lfo_strip(int32_t y0)
{
    cv_text_draw(8, (int32_t)(LVT_BODY_Y + LVT_CARDS_H) + 20 - y0, &cv_font_20,
                 lvt_pal.primary, lvt_pal.bg, lvt_lfo_shape);
}

static void lvt_lfo_draw(void)
{
    uint32_t y;
    lvt_cards_draw();
    for (y = LVT_BODY_Y + LVT_CARDS_H; y < LVT_FOOT_Y; y += CV_STRIP_H) {
        cv_begin(CV_W, CV_STRIP_H, lvt_pal.bg);
        lvt_lfo_strip((int32_t)y);
        cv_blit(0, y);
        cv_swap_buf();
    }
}

static void lvt_lfo_enter(void)
{
    lvt_footer("", "LFO", "");
    lvt_lfo_show();
}

static const ctl_slot_t LFO_CONTROLS[] = {
    { ENC_K1, P_LFRT, 0, 100, 1, 0, "RATE" },
    { ENC_K2, P_LFO,  0, 100, 1, 0, "DEPTH" },
    { ENC_K3, P_LFSH, 0, 5, 1, CTLF_WRAP, "SHAPE" },
    { ENC_K4, P_LFDL, 0, 100, 1, 0, "DELAY" },
};

static const modd_page_t PAGE_LFO = {
    .name      = "LFO",
    .title     = "LFO",
    .view      = VIEW_LFO,
    .flags     = 0,
    .enter     = lvt_lfo_enter,
    .status    = lvt_lfo_show,
    .draw      = lvt_lfo_draw,
    .controls  = LFO_CONTROLS,
    .ncontrols = 4,
    .help_text = "K1  Rate\nK2  Depth\nK3  Shape\nK4  Delay",
};
#endif /* !CONFIG_AUDIO_FELUCCA_STACK_INCLUDED */
