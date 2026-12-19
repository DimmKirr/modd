/* SPDX-License-Identifier: GPL-3.0-only */
/* Copyright (C) 2026 Dmitry Kireev (@DimmKirr) */
/* PHRASES: pattern loader. */

static int lvt_phrases_idx;

static void lvt_phrases_show(void)
{
    char b[8];
    cv_snprintf(b, sizeof b, "%d", lvt_phrases_idx);
    lvt_card_set(0, "PAT", b, "", lvt_pal.primary, lvt_phrases_idx * 1000 / 127);
    lvt_card_set(1, "LOAD", up_has_pat((uint32_t)lvt_phrases_idx) ? "OK" : "EMPTY", "", lvt_pal.primary, -1);
    lvt_card_set(2, "", "", "", lvt_pal.dim, -1);
    lvt_card_set(3, "", "", "", lvt_pal.dim, -1);
}

static void lvt_phrases_draw(void)
{
    lvt_cards_draw();
    lvt_body_fill(LVT_BODY_Y + LVT_CARDS_H, LVT_BODY_H - LVT_CARDS_H);
}

static void lvt_phrases_enter(void)
{
    lvt_footer("", "PHRASES", "");
}

static int phrases_idx_action(int32_t clicks)
{
    int32_t v = lvt_phrases_idx + clicks;
    lvt_phrases_idx = v < 0 ? 0 : (v > 127 ? 127 : v);
    nav_dirty = 1;
    return 1;
}

static int phrases_load_action(int32_t clicks)
{
    if (clicks <= 0) return 0;
    up_load((uint32_t)lvt_phrases_idx);
    nav_dirty = 1;
    return 1;
}

static const ctl_slot_t PHRASES_CONTROLS[] = {
    { ENC_K1, 0, 0, 127, 1, 0, "PAT",  phrases_idx_action },
    { ENC_K2, 0, 0,   0, 0, 0, "LOAD", phrases_load_action },
};

static const modd_page_t PAGE_PHRASES = {
    .name = "PHRASES", .title = "Phrases", .view = VIEW_SAVE, .flags = 0,
    .enter = lvt_phrases_enter, .status = lvt_phrases_show,
    .draw = lvt_phrases_draw,
    .controls = PHRASES_CONTROLS, .ncontrols = 2,
    .help_text = "K1  Pattern\nK2  Load",
};
