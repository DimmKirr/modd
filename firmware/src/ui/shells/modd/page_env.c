/* SPDX-License-Identifier: GPL-3.0-only */
/* Copyright (C) 2026 Dmitry Kireev (@DimmKirr) */
/* ENV: ADSR envelope as 4 cards + an envelope curve. */

static int32_t lvt_env_pts[5][2];

static void lvt_env_show(void)
{
    env_data_t d;
    char b[8];
    env_read(&d);

    cv_snprintf(b, sizeof b, "%d", (int)d.atk);
    lvt_card_set(0, "ATK", b, "", lvt_pal.primary, d.atk * 10);
    cv_snprintf(b, sizeof b, "%d", (int)d.dec);
    lvt_card_set(1, "DEC", b, "", lvt_pal.primary, d.dec * 10);
    cv_snprintf(b, sizeof b, "%d", (int)d.sus);
    lvt_card_set(2, "SUS", b, "%", lvt_pal.primary, d.sus * 10);
    cv_snprintf(b, sizeof b, "%d", (int)d.rel);
    lvt_card_set(3, "REL", b, "", lvt_pal.primary, d.rel * 10);

    {
        int32_t bw = 220, bh = 60;
        int32_t aw = d.atk * bw / 400, dw = d.dec * bw / 400, sw = bw / 4;
        int32_t sh = bh * d.sus / 100, rw = d.rel * bw / 400;
        if (aw < 4) aw = 4;
        if (dw < 4) dw = 4;
        if (rw < 4) rw = 4;
        if (aw + dw + sw + rw > bw) aw = dw = sw = rw = bw / 4;
        lvt_env_pts[0][0] = 0;                 lvt_env_pts[0][1] = bh;
        lvt_env_pts[1][0] = aw;                lvt_env_pts[1][1] = 0;
        lvt_env_pts[2][0] = aw + dw;           lvt_env_pts[2][1] = bh - sh;
        lvt_env_pts[3][0] = aw + dw + sw;      lvt_env_pts[3][1] = bh - sh;
        lvt_env_pts[4][0] = aw + dw + sw + rw; lvt_env_pts[4][1] = bh;
    }
}

/* curve box: x 10, y 82 (10 below the cards), 220 x 60 */
static void lvt_env_strip(int32_t y0)
{
    int32_t ox = 10, oy = (int32_t)(LVT_BODY_Y + LVT_CARDS_H) + 10 - y0, i;
    for (i = 0; i < 4; i++)
        cv_line_t(ox + lvt_env_pts[i][0], oy + lvt_env_pts[i][1],
                  ox + lvt_env_pts[i + 1][0], oy + lvt_env_pts[i + 1][1],
                  lvt_pal.primary, 2);
}

static void lvt_env_draw(void)
{
    uint32_t y;
    lvt_cards_draw();
    for (y = LVT_BODY_Y + LVT_CARDS_H; y < LVT_FOOT_Y; y += CV_STRIP_H) {
        cv_begin(CV_W, CV_STRIP_H, lvt_pal.bg);
        lvt_env_strip((int32_t)y);
        cv_blit(0, y);
        cv_swap_buf();
    }
}


static void lvt_env_enter(void)
{
    lvt_footer("", "ENV", "");
    lvt_env_show();
}

static const ctl_slot_t ENV_CONTROLS[] = {
    { ENC_K1, P_ATK, 0, 100, 1, 0, "ATK" },
    { ENC_K2, P_DEC, 0, 100, 1, 0, "DEC" },
    { ENC_K3, P_SUS, 0, 100, 1, 0, "SUS" },
    { ENC_K4, P_REL, 0, 100, 1, 0, "REL" },
};

static const modd_page_t PAGE_ENV = {
    .name      = "ENV",
    .title     = "Envelope",
    .view      = VIEW_ENV,
    .flags     = 0,
    .enter     = lvt_env_enter,
    .status    = lvt_env_show,
    .draw      = lvt_env_draw,
    .controls  = ENV_CONTROLS,
    .ncontrols = 4,
    .help_text = "K1  Attack\nK2  Decay\nK3  Sustain\nK4  Release",
};
