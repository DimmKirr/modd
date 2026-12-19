/* SPDX-License-Identifier: GPL-3.0-only */
/* Copyright (C) 2026 Dmitry Kireev (@DimmKirr) */
/* SCL: scale root, type, octave and transpose.
 * Under CONFIG_AUDIO_FELUCCA_STACK_INCLUDED this page is replaced by a
 * PG_KNOB_CTL entry in page_knob.c that maps upstream P_ROOT / P_SCALE /
 * P_QUANT / P_TRANS directly. */
#ifndef CONFIG_AUDIO_FELUCCA_STACK_INCLUDED

static const char *const SCL_NOTE_NAMES[] = {
    "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"
};

static const char *const SCL_SCALE_NAMES[] = {
    "Chrom", "Major", "Minor", "Penta", "Blues", "Dorian",
    "Mixol", "Lydian", "Phryg", "Locr", "Harm", "Melod"
};
#define SCL_SCALE_COUNT 12

static char lvt_scl_desc[16];

static void lvt_scl_show(void)
{
    scl_data_t d;
    char b[32];
    uint32_t ri, si;
    scl_read(&d);

    ri = (uint32_t)((d.root % 12 + 12) % 12);
    lvt_card_set(0, "ROOT", SCL_NOTE_NAMES[ri], "", lvt_pal.primary, -1);

    si = (uint32_t)d.scale < SCL_SCALE_COUNT ? (uint32_t)d.scale : 0;
    lvt_card_set(1, "SCALE", SCL_SCALE_NAMES[si], "", lvt_pal.primary, -1);

    cv_snprintf(b, sizeof b, "%s%d", d.octave > 0 ? "+" : "", (int)d.octave);
    lvt_card_set(2, "OCT", b, "", lvt_pal.primary, -1);

    cv_snprintf(b, sizeof b, "%d", (int)d.transpose);
    lvt_card_set(3, "TRANS", b, "st", lvt_pal.primary, -1);

    cv_snprintf(b, sizeof b, "%s %s", SCL_NOTE_NAMES[ri], SCL_SCALE_NAMES[si]);
    cv_snprintf(lvt_scl_desc, sizeof lvt_scl_desc, "%s", b);
}

static void lvt_scl_strip(int32_t y0)
{
    cv_text_draw(8, (int32_t)(LVT_BODY_Y + LVT_CARDS_H) + 20 - y0, &cv_font_20,
                 lvt_pal.primary, lvt_pal.bg, lvt_scl_desc);
}

static void lvt_scl_draw(void)
{
    uint32_t y;
    lvt_cards_draw();
    for (y = LVT_BODY_Y + LVT_CARDS_H; y < LVT_FOOT_Y; y += CV_STRIP_H) {
        cv_begin(CV_W, CV_STRIP_H, lvt_pal.bg);
        lvt_scl_strip((int32_t)y);
        cv_blit(0, y);
        cv_swap_buf();
    }
}

static void lvt_scl_enter(void)
{
    lvt_footer("", "SCL", "");
    lvt_scl_show();
}

static const ctl_slot_t SCL_CONTROLS[] = {
    { ENC_K1, P_ROOT,  0, 11, 1, CTLF_WRAP, "ROOT" },
    { ENC_K2, P_SCALE, 0, 11, 1, CTLF_WRAP, "SCALE" },
    { ENC_K3, P_OCT,   -4, 4, 1, 0, "OCT" },
    { ENC_K4, P_TRANS, -12, 12, 1, 0, "TRANS" },
};

static const modd_page_t PAGE_SCL = {
    .name      = "SCL",
    .title     = "Scale",
    .view      = VIEW_SCL,
    .flags     = 0,
    .enter     = lvt_scl_enter,
    .status    = lvt_scl_show,
    .draw      = lvt_scl_draw,
    .controls  = SCL_CONTROLS,
    .ncontrols = 4,
    .help_text = "K1  Root note\nK2  Scale\nK3  Octave\nK4  Transpose",
};
#endif /* !CONFIG_AUDIO_FELUCCA_STACK_INCLUDED */
