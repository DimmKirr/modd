// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Dmitry Kireev (@DimmKirr)
/* LLM: OpenRouter demo — press a key, get a famous song in that key. */

static const char *const LLM_NOTE_NAMES[] = {
    "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"
};

#define LLM_PAGE_IDLE     0
#define LLM_PAGE_ASKING   1
#define LLM_PAGE_DONE     2
#define LLM_PAGE_ERROR    3

static struct {
    lv_obj_t *title_lbl;
    lv_obj_t *body_lbl;
    lv_obj_t *hint_lbl;
    uint8_t   state;
    uint8_t   last_note;      /* 0..11 */
    char      prompt[128];
} lvt_llm;

static void lvt_llm_ask(uint8_t note12)
{
    lvt_llm.last_note = note12;
    lv_snprintf(lvt_llm.prompt, sizeof lvt_llm.prompt,
        "Name one famous song in the key of %s major. "
        "Reply with only the song title and artist, nothing else.",
        LLM_NOTE_NAMES[note12 % 12u]);

    if (llm_generate(lvt_llm.prompt) == 0) {
        lvt_llm.state = LLM_PAGE_ASKING;
        toast_status("ASKING...");
        lvt_text(lvt_llm.title_lbl, LLM_NOTE_NAMES[note12 % 12u]);
        lvt_text(lvt_llm.body_lbl, "");
        lv_obj_set_hidden(lvt_llm.hint_lbl, 1);
    } else {
        lvt_llm.state = LLM_PAGE_ERROR;
        toast_error("LLM BUSY");
    }
}

static void lvt_llm_show(void)
{
    const struct llm_data *d = llm_get();

    if (lvt_llm.state == LLM_PAGE_ASKING) {
        if (d->valid) {
            lvt_llm.state = LLM_PAGE_DONE;
            toast_clear();
            lvt_text(lvt_llm.body_lbl, d->text);
        } else if (d->error) {
            lvt_llm.state = LLM_PAGE_ERROR;
            toast_error("NO REPLY");
            lvt_text(lvt_llm.body_lbl, "check WiFi or API key");
        }
    }
}

static void lvt_llm_enter(void)
{
    lv_obj_t *body = lvt_page_begin(), *panel;
    home_data_t hd;

    panel = lvt_panel(body);
    lv_obj_set_flex_align(panel, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_all(panel, 12, 0);
    lv_obj_set_style_pad_row(panel, 8, 0);

    lvt_llm.title_lbl = lv_label_create(panel);
    lv_obj_set_style_text_font(lvt_llm.title_lbl, &lv_font_montserrat_20, 0);
    lv_label_set_text_static(lvt_llm.title_lbl, "");

    lvt_llm.body_lbl = lv_label_create(panel);
    lv_obj_set_width(lvt_llm.body_lbl, lv_pct(100));
    lv_label_set_long_mode(lvt_llm.body_lbl, LV_LABEL_LONG_MODE_WRAP);
    lv_label_set_text_static(lvt_llm.body_lbl, "");

    lvt_llm.hint_lbl = lv_label_create(panel);
    lv_obj_add_style(lvt_llm.hint_lbl, &lvt_st_dim, 0);
    lv_obj_add_style(lvt_llm.hint_lbl, &lvt_st_small, 0);
    lv_label_set_text_static(lvt_llm.hint_lbl, "press a key");

    net_need();
    lvt_llm.state = LLM_PAGE_IDLE;

    /* if the user already has a root note, show it as the starting hint */
    home_read(&hd);
    lvt_llm.last_note = hd.root;
    lvt_footer("", "LLM", "");
}

static void lvt_llm_leave(void)
{
    net_release();
}

static int lvt_llm_key(uint32_t note, uint32_t vel)
{
    if (!vel) return 0;
    lvt_llm_ask((uint8_t)(note % 12u));
    return 1;
}

static int lvt_llm_button(uint32_t id, uint32_t down)
{
    if (!down && id == BTN_PLAY) {
        lvt_llm_ask(lvt_llm.last_note);
        return 1;
    }
    return 0;
}

static const modd_page_t PAGE_LLM = {
    .name   = "LLM",
    .title  = "Song Finder",
    .view   = VIEW_CONN,
    .flags  = PAGEF_SYSTEM,
    .enter  = lvt_llm_enter,
    .leave  = lvt_llm_leave,
    .status = lvt_llm_show,
    .key    = lvt_llm_key,
    .button = lvt_llm_button,
    .help_text =
        "KEY     Ask for a song\n"
        "PLAY    Retry last key",
};
