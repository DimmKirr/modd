// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Dmitry Kireev (@DimmKirr)
/* EDIT: engine-specific parameters E0..E7. */

static struct {
    char eng_name[24];
    char elbl[4][4], eval[4][8];
} lvt_edit;

static void lvt_edit_show(void)
{
    edit_data_t d;
    char b[8];
    uint32_t k;
    edit_read(&d);

    for (k = 0; k < 4u; k++) {
        cv_snprintf(b, sizeof b, "E%u", (unsigned)k);
        {
            char v[8];
            cv_snprintf(v, sizeof v, "%d", (int)d.e[k]);
            lvt_card_set(k, b, v, "", lvt_pal.primary, -1);
        }
    }

    cv_snprintf(lvt_edit.eng_name, sizeof lvt_edit.eng_name, "P%02u %s",
                (unsigned)(d.preset % 100u), d.engine_name);

    for (k = 0; k < 4u; k++) {
        cv_snprintf(lvt_edit.elbl[k], sizeof lvt_edit.elbl[k], "E%u", (unsigned)(k + 4u));
        cv_snprintf(lvt_edit.eval[k], sizeof lvt_edit.eval[k], "%d", (int)d.e[k + 4]);
    }
}

static void lvt_edit_strip(int32_t y0)
{
    int32_t by = (int32_t)(LVT_BODY_Y + LVT_CARDS_H) - y0;
    uint32_t k;
    cv_text_draw(8, by + 4, &cv_font_14, lvt_pal.text, lvt_pal.bg, lvt_edit.eng_name);
    cv_rect(0, by + 26, (int32_t)CV_W, 1, lvt_pal.line);
    for (k = 0; k < 4u; k++) {
        int32_t ry = by + 34 + (int32_t)k * 20;
        cv_text_draw(8, ry, &cv_font_10, lvt_pal.mid, lvt_pal.bg, lvt_edit.elbl[k]);
        cv_text_draw(38, ry, &cv_font_10, lvt_pal.text, lvt_pal.bg, lvt_edit.eval[k]);
    }
}

static void lvt_edit_draw(void)
{
    uint32_t y;
    lvt_cards_draw();
    for (y = LVT_BODY_Y + LVT_CARDS_H; y < LVT_FOOT_Y; y += CV_STRIP_H) {
        cv_begin(CV_W, CV_STRIP_H, lvt_pal.bg);
        lvt_edit_strip((int32_t)y);
        cv_blit(0, y);
        cv_swap_buf();
    }
}


static void lvt_edit_enter(void)
{
    lvt_footer("", "EDIT", "");
    lvt_edit_show();
}

static const ctl_slot_t EDIT_CONTROLS[] = {
    { ENC_K1, P_E0, -128, 127, 1, 0, "E0" },
    { ENC_K2, P_E1, -128, 127, 1, 0, "E1" },
    { ENC_K3, P_E2, -128, 127, 1, 0, "E2" },
    { ENC_K4, P_E3, -128, 127, 1, 0, "E3" },
};

static const modd_page_t PAGE_EDIT = {
    .name      = "EDIT",
    .title     = "Edit",
    .view      = VIEW_EDIT,
    .flags     = 0,
    .enter     = lvt_edit_enter,
    .status    = lvt_edit_show,
    .draw      = lvt_edit_draw,
    .controls  = EDIT_CONTROLS,
    .ncontrols = 4,
    .help_text = "K1-K4  Engine params E0-E3",
};
