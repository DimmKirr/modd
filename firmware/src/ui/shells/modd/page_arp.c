/* SPDX-License-Identifier: GPL-3.0-only */
/* Copyright (C) 2026 Dmitry Kireev (@DimmKirr) */
/* ARP: arpeggiator mode, tempo, range and gate.
 * Under CONFIG_AUDIO_FELUCCA_STACK_INCLUDED this page is replaced by a
 * PG_KNOB_CTL entry in page_knob.c that maps upstream P_AMODE / P_ARATE /
 * P_AOCT / P_AGATE directly. */
#ifndef CONFIG_AUDIO_FELUCCA_STACK_INCLUDED

static const char *const ARP_MODE_NAMES[] = {
    "Off", "Up", "Down", "Up/Down", "Random", "Order"
};
#define ARP_MODE_COUNT 6

static char lvt_arp_mode[16];

static void lvt_arp_show(void)
{
    arp_data_t d;
    char b[8];
    uint32_t mi;
    arp_read(&d);

    cv_snprintf(b, sizeof b, "%d", (int)d.mode);
    lvt_card_set(0, "MODE", b, "", lvt_pal.primary, -1);
    cv_snprintf(b, sizeof b, "%d", (int)d.tempo);
    lvt_card_set(1, "TEMPO", b, "", lvt_pal.primary, d.tempo * 10);
    cv_snprintf(b, sizeof b, "%d", (int)d.range);
    lvt_card_set(2, "RANGE", b, "oct", lvt_pal.primary, -1);
    cv_snprintf(b, sizeof b, "%d", (int)d.gate);
    lvt_card_set(3, "GATE", b, "%", lvt_pal.primary, d.gate * 10);

    mi = (uint32_t)d.mode < ARP_MODE_COUNT ? (uint32_t)d.mode : 0;
    cv_snprintf(lvt_arp_mode, sizeof lvt_arp_mode, "%s", ARP_MODE_NAMES[mi]);
}

static void lvt_arp_strip(int32_t y0)
{
    cv_text_draw(8, (int32_t)(LVT_BODY_Y + LVT_CARDS_H) + 20 - y0, &cv_font_20,
                 lvt_pal.primary, lvt_pal.bg, lvt_arp_mode);
}

static void lvt_arp_draw(void)
{
    uint32_t y;
    lvt_cards_draw();
    for (y = LVT_BODY_Y + LVT_CARDS_H; y < LVT_FOOT_Y; y += CV_STRIP_H) {
        cv_begin(CV_W, CV_STRIP_H, lvt_pal.bg);
        lvt_arp_strip((int32_t)y);
        cv_blit(0, y);
        cv_swap_buf();
    }
}

static void lvt_arp_enter(void)
{
    lvt_footer("", "ARP", "");
    lvt_arp_show();
}

static const ctl_slot_t ARP_CONTROLS[] = {
    { ENC_K1, P_ARP,   0, 5, 1, CTLF_WRAP, "MODE" },
    { ENC_K2, P_ARTM,  0, 100, 1, 0, "TEMPO" },
    { ENC_K3, P_ARNG,  0, 4, 1, 0, "RANGE" },
    { ENC_K4, P_AGATE, 0, 100, 1, 0, "GATE" },
};

static const modd_page_t PAGE_ARP = {
    .name      = "ARP",
    .title     = "Arpeggiator",
    .view      = VIEW_ARP,
    .flags     = 0,
    .enter     = lvt_arp_enter,
    .status    = lvt_arp_show,
    .draw      = lvt_arp_draw,
    .controls  = ARP_CONTROLS,
    .ncontrols = 4,
    .help_text = "K1  Mode\nK2  Tempo\nK3  Range\nK4  Gate",
};
#endif /* !CONFIG_AUDIO_FELUCCA_STACK_INCLUDED */
