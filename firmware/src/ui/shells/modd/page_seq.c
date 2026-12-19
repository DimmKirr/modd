// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Dmitry Kireev (@DimmKirr)
/* SEQ: 16-step sequencer view — velocity bars and step cursor. */

#define LVT_SEQ_BARS 16u

static struct {
    uint8_t  vel[LVT_SEQ_BARS];
    uint8_t  cur[LVT_SEQ_BARS];     /* 1: the bar is the playing step */
    uint32_t pos;
} lvt_seq;

static void lvt_seq_show(void)
{
    const track_t *t = modd_trk(modd_sel());
    uint32_t k;
    char b[8];

    for (k = 0; k < 4u && k < NSTEP; k++) {
        uint32_t si = lvt_seq.pos + k;
        if (si >= NSTEP) si = 0;
        cv_snprintf(b, sizeof b, "%u", (unsigned)(si + 1u));
        lvt_card_set(k, b, "", "", lvt_pal.primary, -1);
        cv_snprintf(b, sizeof b, "%u", (unsigned)t->step[si].vel);
        cv_strncpy(lvt_card[k].value, b, 7);
        lvt_card[k].value[7] = 0;
    }

    for (k = 0; k < LVT_SEQ_BARS; k++) {
        uint32_t si = lvt_seq.pos / LVT_SEQ_BARS * LVT_SEQ_BARS + k;
        int32_t v = si < NSTEP ? t->step[si].vel : 0;
        if (v > 127) v = 127;
        lvt_seq.vel[k] = (uint8_t)v;
        lvt_seq.cur[k] = si == t->seq_idx;
    }
}

#define SEQ_BAR_W 10
#define SEQ_BAR_H 70
#define SEQ_BAR_Y 30

static void lvt_seq_draw(void)
{
    uint32_t s, k;
    lvt_cards_draw();
    for (s = 0; s < 6u; s++) {
        int32_t oy = -(int32_t)(s * CV_STRIP_H);
        cv_begin(CV_W, CV_STRIP_H, lvt_pal.bg);
        for (k = 0; k < LVT_SEQ_BARS; k++) {
            int32_t x = 4 + (int32_t)k * 14 + 2;
            int32_t h = (int32_t)lvt_seq.vel[k] * SEQ_BAR_H / 127;
            uint16_t col = lvt_seq.cur[k] ? lvt_pal.accent : lvt_pal.primary;
            cv_rrect(x, oy + SEQ_BAR_Y, SEQ_BAR_W, SEQ_BAR_H, 2, lvt_pal.line, lvt_pal.bg);
            if (h > 0)
                cv_rrect(x, oy + SEQ_BAR_Y + SEQ_BAR_H - h, SEQ_BAR_W, h, 2, col, lvt_pal.line);
        }
        cv_blit(0, LVT_BODY_Y + LVT_CARDS_H + s * CV_STRIP_H);
        cv_swap_buf();
    }
}

static void lvt_seq_enter(void)
{
    lvt_seq.pos = 0;
    lvt_footer("", "SEQ", "");
    lvt_seq_show();
}

static int lvt_seq_select(int32_t clicks)
{
    int32_t p = (int32_t)lvt_seq.pos + clicks;
    if (p < 0) p = 0;
    if (p >= (int32_t)NSTEP) p = (int32_t)NSTEP - 1;
    lvt_seq.pos = (uint32_t)p;
    return 1;
}

#ifdef CONFIG_AUDIO_FELUCCA_STACK_INCLUDED
static const ctl_slot_t *const SEQ_CONTROLS = NULL;
#define SEQ_NCONTROLS 0
#else
static const ctl_slot_t SEQ_CONTROLS_ARR[] = {
    { ENC_SELECT, P_COUNT, 0, NSTEP - 1, 1, 0, "STEP", lvt_seq_select },
};
#define SEQ_CONTROLS SEQ_CONTROLS_ARR
#define SEQ_NCONTROLS 1
#endif

static const modd_page_t PAGE_SEQ = {
    .name      = "SEQ",
    .title     = "Sequencer",
    .view      = VIEW_SEQ,
    .flags     = 0,
    .enter     = lvt_seq_enter,
    .status    = lvt_seq_show,
    .draw      = lvt_seq_draw,
    .controls  = SEQ_CONTROLS,
    .ncontrols = SEQ_NCONTROLS,
    .help_text =
#ifdef CONFIG_AUDIO_FELUCCA_STACK_INCLUDED
        "K1-K4  Step velocity",
#else
        "SELECT  Step cursor\nK1-K4  Step velocity",
#endif
};
