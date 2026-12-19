// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Dmitry Kireev (@DimmKirr)
/* ABOUT: firmware name, version, uptime. */

static struct {
    char name[24], version[16], build[16], commit[16], uptime[16];
} lvt_about;

static void lvt_about_copy(char *dst, uint32_t n, const char *src)
{
    cv_snprintf(dst, n, "%s", src ? src : "");
}

static void lvt_about_show(void)
{
    about_data_t d;
    char b[32];
    uint32_t h, m, s;
    about_read(&d);

    lvt_about_copy(lvt_about.name, sizeof lvt_about.name, d.fw_name);
    lvt_about_copy(lvt_about.version, sizeof lvt_about.version, d.fw_version);

    if (d.build_time) {
        uint32_t day = d.build_time / 86400u;
        uint32_t y = 1970u + (day * 4u + 2u) / 1461u;
        uint32_t doy = day - (365u * (y - 1970u) + (y - 1969u) / 4u);
        static const uint16_t cum[] = {0,31,59,90,120,151,181,212,243,273,304,334};
        uint32_t mo = 11;
        while (mo && doy < cum[mo]) mo--;
        cv_snprintf(lvt_about.build, sizeof lvt_about.build, "%u-%02u-%02u", (unsigned)y, (unsigned)(mo + 1), (unsigned)(doy - cum[mo] + 1));
    }

    lvt_about_copy(lvt_about.commit, sizeof lvt_about.commit, d.git_sha);

    h = d.uptime_s / 3600u;
    m = (d.uptime_s / 60u) % 60u;
    s = d.uptime_s % 60u;
    cv_snprintf(lvt_about.uptime, sizeof lvt_about.uptime, "%u:%02u:%02u",
                (unsigned)h, (unsigned)m, (unsigned)s);
}

static void lvt_about_strip(int32_t y0)
{
    int32_t y = (int32_t)LVT_BODY_Y + 20 - y0;
    cv_text_draw(8, y, &cv_font_20, lvt_pal.primary, lvt_pal.bg, lvt_about.name);
    cv_text_draw(8, y + 26, &cv_font_14, lvt_pal.mid, lvt_pal.bg, lvt_about.version);
    lvt_rule_draw(y + 50);
    lvt_caption_draw(8, y + 58, "BUILD");
    cv_text_draw(8, y + 70, &cv_font_14, lvt_pal.text, lvt_pal.bg, lvt_about.build);
    lvt_caption_draw(8, y + 92, "COMMIT");
    cv_text_draw(8, y + 104, &cv_font_14, lvt_pal.text, lvt_pal.bg, lvt_about.commit);
    lvt_caption_draw(8, y + 126, "UPTIME");
    cv_text_draw(8, y + 138, &cv_font_14, lvt_pal.text, lvt_pal.bg, lvt_about.uptime);
}

static void lvt_about_draw(void)
{
    uint32_t y;
    for (y = LVT_BODY_Y; y < LVT_FOOT_Y; y += CV_STRIP_H) {
        cv_begin(CV_W, CV_STRIP_H, lvt_pal.bg);
        lvt_about_strip((int32_t)y);
        cv_blit(0, y);
        cv_swap_buf();
    }
}

static void lvt_about_enter(void)
{
    lvt_footer("", "ABOUT", "");
    lvt_about_show();
}

static const modd_page_t PAGE_ABOUT = {
    .name      = "ABOUT",
    .title     = "About",
    .view      = VIEW_GLO,
    .flags     = PAGEF_SYSTEM,
    .enter     = lvt_about_enter,
    .status    = lvt_about_show,
    .draw      = lvt_about_draw,
};
