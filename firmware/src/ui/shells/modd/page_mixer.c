// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Dmitry Kireev (@DimmKirr)
/* MIXER: 4 track levels as cards + vertical bar visualisation. */

static struct {
    uint8_t  level[NTRK];
    uint8_t  selected;
} lvt_mixer;

static void lvt_mixerer_show(void)
{
    mixer_data_t d;
    char b[8];
    uint32_t k;
    mixer_read(&d);
    lvt_mixer.selected = (uint8_t)d.selected;

    for (k = 0; k < NTRK; k++) {
        cv_snprintf(b, sizeof b, "T%u", (unsigned)(k + 1u));
        lvt_card_set(k, b, "", "", k == d.selected ? lvt_pal.trk_c[k] : lvt_pal.mid,
                     d.level[k] * 10);
        cv_snprintf(b, sizeof b, "%d", (int)d.level[k]);
        cv_strncpy(lvt_card[k].value, b, 7);
        lvt_card[k].value[7] = 0;
        lvt_mixer.level[k] = (uint8_t)(d.level[k] > 100 ? 100 : d.level[k] < 0 ? 0 : d.level[k]);
    }
}

#define MIXER_BAR_W 24
#define MIXER_BAR_H 80
#define MIXER_BAR_Y 22      /* top of the bars inside the body below the cards */

static void lvt_mixerer_draw(void)
{
    uint32_t s, k;
    lvt_cards_draw();
    for (s = 0; s < 6u; s++) {
        int32_t oy = -(int32_t)(s * CV_STRIP_H);
        cv_begin(CV_W, CV_STRIP_H, lvt_pal.bg);
        for (k = 0; k < NTRK; k++) {
            int32_t cx = (int32_t)CV_W / (int32_t)NTRK * (int32_t)k + (int32_t)CV_W / (2 * (int32_t)NTRK);
            int32_t x = cx - MIXER_BAR_W / 2;
            int32_t h = (int32_t)lvt_mixer.level[k] * MIXER_BAR_H / 100;
            uint16_t col = k == lvt_mixer.selected ? lvt_pal.trk_c[k] : lvt_pal.mid;
            char lb[4];
            cv_rrect(x, oy + MIXER_BAR_Y, MIXER_BAR_W, MIXER_BAR_H, 3, lvt_pal.line, lvt_pal.bg);
            if (h > 0)
                cv_rrect(x, oy + MIXER_BAR_Y + MIXER_BAR_H - h, MIXER_BAR_W, h, 3, col, lvt_pal.line);
            cv_snprintf(lb, sizeof lb, "T%u", (unsigned)(k + 1u));
            cv_text_aligned(cx - 20, oy + MIXER_BAR_Y + MIXER_BAR_H + 6, 40, &cv_font_10,
                            lvt_pal.dim, lvt_pal.bg, lb, CV_ALIGN_CENTER);
        }
        cv_blit(0, LVT_BODY_Y + LVT_CARDS_H + s * CV_STRIP_H);
        cv_swap_buf();
    }
}

static void lvt_mixerer_enter(void)
{
    lvt_footer("", "MIXER", "");
    lvt_mixerer_show();
}

static int lvt_mixerer_select(int32_t clicks)
{
    int32_t s = (int32_t)modd_sel() + clicks;
    if (s < 0) s = 0;
    if (s >= (int32_t)NTRK) s = (int32_t)NTRK - 1;
    modd_sel_set((uint32_t)s);
    return 1;
}

#ifdef CONFIG_AUDIO_FELUCCA_STACK_INCLUDED
static const ctl_slot_t MIXER_CONTROLS[] = {
    { ENC_K1, P_LEVEL, 0, 127, 1, 0, "LVL" },
    { ENC_K2, P_PAN,  -64, 63, 1, 0, "PAN" },
    { ENC_K3, P_REV,   0, 127, 1, 0, "REV" },
    { ENC_K4, P_MUTE,  0,   1, 1, 0, "MUTE" },
};
#define MIXER_NCONTROLS 4
#else
static const ctl_slot_t MIXER_CONTROLS[] = {
    { ENC_SELECT, P_COUNT, 0, NTRK - 1, 1, 0, "TRK", lvt_mixerer_select },
    { ENC_K1, P_LEVEL, 0, 100, 1, CTLF_TRACK, "LVL1" },
    { ENC_K2, P_LEVEL, 0, 100, 1, CTLF_TRACK, "LVL2" },
    { ENC_K3, P_LEVEL, 0, 100, 1, CTLF_TRACK, "LVL3" },
    { ENC_K4, P_LEVEL, 0, 100, 1, CTLF_TRACK, "LVL4" },
};
#define MIXER_NCONTROLS 5
#endif

static const modd_page_t PAGE_MIXER = {
    .name      = "MIXER",
    .title     = "Mixer",
    .view      = VIEW_HOME,
    .flags     = 0,
    .enter     = lvt_mixerer_enter,
    .status    = lvt_mixerer_show,
    .draw      = lvt_mixerer_draw,
    .controls  = MIXER_CONTROLS,
    .ncontrols = MIXER_NCONTROLS,
    .help_text =
#ifdef CONFIG_AUDIO_FELUCCA_STACK_INCLUDED
        "ALGO    Track 1-4\n"
        "K1 LVL  K2 PAN  K3 REV  K4 MUTE",
#else
        "SELECT  Track\nK1-K4  Track 1-4 level",
#endif
};
