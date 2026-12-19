/* SPDX-License-Identifier: GPL-3.0-only */
/* Copyright (C) 2026 Dmitry Kireev (@DimmKirr) */
/* SONG: global song state: tempo, transport, selected track. K1 sets the BPM. */

static void lvt_song_show(void)
{
    char b[8];
    cv_snprintf(b, sizeof b, "%d", (int)modd_gp(G_BPM));
    lvt_card_set(0, "BPM", b, "", lvt_pal.primary, (modd_gp(G_BPM) - 20) * 1000 / 280);
    lvt_card_set(1, "STATE", song.playing ? "PLAY" : "STOP", "", lvt_pal.primary, -1);
    cv_snprintf(b, sizeof b, "%d", (int)modd_sel() + 1);
    lvt_card_set(2, "TRACK", b, "", lvt_pal.primary, -1);
    lvt_card_set(3, "---", "---", "", lvt_pal.dim, -1);
}

static void lvt_song_draw(void)
{
    lvt_cards_draw();
    lvt_body_fill(LVT_BODY_Y + LVT_CARDS_H, LVT_BODY_H - LVT_CARDS_H);
}

static void lvt_song_enter(void)
{
    lvt_footer("", "SONG", "");
}

static const ctl_slot_t SONG_CONTROLS[] = {
    { ENC_K1, G_BPM, 20, 300, 1, CTLF_GLOBAL, "BPM" },
};

static const modd_page_t PAGE_SONG = {
    .name      = "SONG",
    .title     = "Song",
    .view      = VIEW_GLO,
    .flags     = 0,
    .enter     = lvt_song_enter,
    .status    = lvt_song_show,
    .draw = lvt_song_draw,
    .controls  = SONG_CONTROLS,
    .ncontrols = 1,
    .help_text = "K1  BPM",
};
