/* SPDX-License-Identifier: GPL-3.0-only */
/* Copyright (C) 2026 Dmitry Kireev (@DimmKirr) */
/* VOICE: voice count, hold, glide and unison.
 * Under CONFIG_AUDIO_FELUCCA_STACK_INCLUDED this page is replaced by a
 * PG_KNOB_CTL entry in page_knob.c that maps upstream P_VOICE / P_GLIDE /
 * P_GLMODE / P_PRIO directly. */
#ifndef CONFIG_AUDIO_FELUCCA_STACK_INCLUDED

static void lvt_voice_show(void)
{
    voice_data_t d;
    char b[8];
    voice_read(&d);

    cv_snprintf(b, sizeof b, "%d", (int)d.voices);
    lvt_card_set(0, "VCE", b, "", lvt_pal.primary, -1);
    cv_snprintf(b, sizeof b, "%d", (int)d.hold);
    lvt_card_set(1, "HOLD", b, "", lvt_pal.primary, -1);
    cv_snprintf(b, sizeof b, "%d", (int)d.glide);
    lvt_card_set(2, "GLD", b, "ms", lvt_pal.primary, d.glide * 10);
    cv_snprintf(b, sizeof b, "%d", (int)d.unison);
    lvt_card_set(3, "UNI", b, "", lvt_pal.primary, -1);
}

static void lvt_voice_draw(void)
{
    lvt_cards_draw();
    lvt_body_fill(LVT_BODY_Y + LVT_CARDS_H, LVT_BODY_H - LVT_CARDS_H);
}

static void lvt_voice_enter(void)
{
    lvt_footer("", "VOICE", "");
}

static const ctl_slot_t VOICE_CONTROLS[] = {
    { ENC_K1, P_MONO, 0, 1, 1, 0, "VCE" },
    { ENC_K2, P_HOLD, 0, 1, 1, 0, "HOLD" },
    { ENC_K3, P_GLI,  0, 100, 1, 0, "GLD" },
    { ENC_K4, P_UNI,  0, 8, 1, 0, "UNI" },
};

static const modd_page_t PAGE_VOICE = {
    .name      = "VOICE",
    .title     = "Voice",
    .view      = VIEW_EDIT,
    .flags     = 0,
    .enter     = lvt_voice_enter,
    .status    = lvt_voice_show,
    .draw = lvt_voice_draw,
    .controls  = VOICE_CONTROLS,
    .ncontrols = 4,
    .help_text = "K1  Mono / Poly\nK2  Hold\nK3  Glide\nK4  Unison",
};
#endif /* !CONFIG_AUDIO_FELUCCA_STACK_INCLUDED */
