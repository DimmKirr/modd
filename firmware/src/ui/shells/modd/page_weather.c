// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Dmitry Kireev (@DimmKirr)
/* WX: the weather report as
 * canvas draw calls.
 *
 *   cards   TEMP, HUM, WIND, WMO; "---" without a report
 *   sky     a gradient in the selected track's colour: temperature, condition, and
 *           "City, CC  82%  7.2 KM/H"
 *   state   "Fetching..." before the first report, "No Data" / "check WiFi" when a fetch failed
 *   footer  the city, "---" without a report
 *
 * Data: wx_read() (ui/page_data.c), what the REST API's WX data is made of. Opening the
 * page starts a fetch when there is no report; PLAY starts one at any time. */

#include "felucca/shell/weather_colors.h"   /* weather_condition_name() */

static struct {
    char      temp[24], cond[24], info[48];
    uint16_t  sky_top, sky_bot;
    uint32_t  shown_ms;             /* updated_ms of the report on screen */
    uint8_t   shown;                /* 0 nothing yet, 1 fetching, 2 no data, 3 report */
    uint8_t   shown_trk;
} lvt_wx;

static void lvt_wx_show(void)
{
    static const char *const CAP[4] = { "TEMP", "HUM", "WIND", "WMO" };
    wx_data_t d;
    const struct weather_data *w;
    char v[4][12];
    uint8_t now;
    uint32_t i;

    wx_read(&d);
    w = d.w;
    now = w->valid ? 3 : d.fetching ? 1 : 2;
    if (now == lvt_wx.shown && lvt_wx.shown_trk == lvt_pal.trk &&
        (now != 3 || w->updated_ms == lvt_wx.shown_ms))
        return;
    lvt_wx.shown = now;
    lvt_wx.shown_ms = w->updated_ms;
    lvt_wx.shown_trk = lvt_pal.trk;

    lvt_footer("", now == 3 ? w->city : "---", "");
    if (now != 3) {
        for (i = 0; i < 4u; i++)
            lvt_card_set(i, CAP[i], "---", "", lvt_pal.dim, -1);
        return;
    }

    {
        int32_t t = w->temp_c, a = t < 0 ? -t : t;
#ifdef CONFIG_WEATHER_UNIT_F
        const char *unit = "F", *speed = "MPH";
#else
        const char *unit = "C", *speed = "KM/H";
#endif
        cv_snprintf(v[0], sizeof v[0], "%s%d.%d", t < 0 ? "-" : "", (int)(a / 10), (int)(a % 10));
        cv_snprintf(lvt_wx.temp, sizeof lvt_wx.temp, "%s %s", v[0], unit);
        cv_snprintf(v[1], sizeof v[1], "%u%%", (unsigned)w->humidity);
        cv_snprintf(v[2], sizeof v[2], "%u.%u", (unsigned)(w->wind_kmh / 10u), (unsigned)(w->wind_kmh % 10u));
        cv_snprintf(v[3], sizeof v[3], "%u", (unsigned)w->wmo_code);
        if (w->city[0] && w->country[0])
            cv_snprintf(lvt_wx.info, sizeof lvt_wx.info, "%s, %s  %s  %s %s", w->city, w->country, v[1], v[2], speed);
        else
            cv_snprintf(lvt_wx.info, sizeof lvt_wx.info, "%s%s%s  %s %s", w->city, w->city[0] ? "  " : "", v[1], v[2], speed);
    }
    for (i = 0; i < 4u; i++)
        lvt_card_set(i, CAP[i], v[i], "", i ? lvt_pal.text : lvt_pal.primary, -1);
    cv_strncpy(lvt_wx.cond, weather_condition_name(w->wmo_code), sizeof lvt_wx.cond - 1u);
    lvt_wx.cond[sizeof lvt_wx.cond - 1u] = 0;
    lvt_wx.sky_top = cv_mix(lvt_pal.bg, lvt_pal.primary, 40);
    lvt_wx.sky_bot = cv_mix(lvt_pal.surf, lvt_pal.primary, 20);
}

#define WX_SKY_X 8
#define WX_SKY_Y 6
#define WX_SKY_W 224
#define WX_SKY_H 132

static void lvt_wx_draw(void)
{
    uint32_t s;
    lvt_cards_draw();
    for (s = 0; s < 6u; s++) {
        int32_t oy = -(int32_t)(s * CV_STRIP_H);
        int32_t y, y0 = (int32_t)(s * CV_STRIP_H);
        cv_begin(CV_W, CV_STRIP_H, lvt_pal.bg);
        if (lvt_wx.shown == 3) {
            /* vertical gradient, one row at a time inside this strip */
            for (y = 0; y < (int32_t)CV_STRIP_H; y++) {
                int32_t sy = y0 + y - WX_SKY_Y;
                if (sy >= 0 && sy < WX_SKY_H)
                    cv_rect(WX_SKY_X, y, WX_SKY_W, 1,
                            cv_mix(lvt_wx.sky_top, lvt_wx.sky_bot, sy * 100 / WX_SKY_H));
            }
            cv_text_draw(WX_SKY_X + 8, oy + WX_SKY_Y + 8, &cv_font_20, lvt_pal.text,
                         cv_mix(lvt_wx.sky_top, lvt_wx.sky_bot, 10), lvt_wx.temp);
            cv_text_draw(WX_SKY_X + 8, oy + WX_SKY_Y + 36, &cv_font_14, lvt_pal.text,
                         cv_mix(lvt_wx.sky_top, lvt_wx.sky_bot, 30), lvt_wx.cond);
            cv_text_draw(WX_SKY_X + 8, oy + WX_SKY_Y + WX_SKY_H - 18, &cv_font_10, lvt_pal.mid,
                         cv_mix(lvt_wx.sky_top, lvt_wx.sky_bot, 95), lvt_wx.info);
        } else {
            cv_text_aligned(0, oy + 50, (int32_t)CV_W, &cv_font_14, lvt_pal.dim, lvt_pal.bg,
                            lvt_wx.shown == 1 ? "Fetching..." : "No Data", CV_ALIGN_CENTER);
            if (lvt_wx.shown == 2)
                cv_text_aligned(0, oy + 72, (int32_t)CV_W, &cv_font_10, lvt_pal.dim, lvt_pal.bg,
                                "check WiFi", CV_ALIGN_CENTER);
        }
        cv_blit(0, LVT_BODY_Y + LVT_CARDS_H + s * CV_STRIP_H);
        cv_swap_buf();
    }
}

static void lvt_wx_enter(void)
{
    net_need();                         /* the page needs the network while it is open */
    lvt_wx.shown = 0;
    lvt_wx_show();
    if (!weather_get()->valid && !weather_fetching())
        weather_fetch_start();
}

static void lvt_wx_leave(void)
{
    net_release();
}

static int lvt_wx_button(uint32_t id, uint32_t down)
{
    if (!down && id == BTN_PLAY) {
        weather_fetch_start();
        return 1;
    }
    return 0;
}

static const modd_page_t PAGE_WEATHER = {
    .name   = "WX",
    .title  = "Weather",
    .view   = VIEW_CONN,
    .flags  = PAGEF_SYSTEM,
    .enter  = lvt_wx_enter,
    .leave  = lvt_wx_leave,
    .status = lvt_wx_show,
    .draw   = lvt_wx_draw,
    .button = lvt_wx_button,
    .help_text =
        "PLAY    Refresh",
};
