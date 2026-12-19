// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Dmitry Kireev (@DimmKirr)
/* MENU (Settings): every SYS_MENU item (modd_sys_menu.h) by tab, via canvas draw calls.
 *
 *   tabs     the tabs that have something: DISPLAY always (PALETTE), NETWORK with the
 *            network readout (CONFIG_SYS_MENU_NETWORK), the rest when they have items
 *   rows     name and value; an OFF/ON item shows a switch, the selected row is raised
 *   DISPLAY  PALETTE first: four swatches of the palette's track colours and its name
 *   NETWORK  its items, then LINK, IP, GATEWAY, DNS (net_read, ui/page_data.c)
 *   footer   the selected item's previous and next values: what OCT- and OCT+ set
 *
 * SELECT changes the tab, ALGO the row, OCT+ / OCT- step the value (wrapping). The REST API's /modd/menu/<tab> asks for a tab through mset.req; it is
 * taken when the page is entered or on the next frame.
 *
 *   INSTR    (CONFIG_DOCK) the list widget (list.c) over LIST_INSTR (dock/dock_list.c):
 *            modd's engines, the installed dock modules and the .dock files on a USB disk;
 *            ALGO moves, OCT+ starts one (installing it from the disk first, its progress in
 *            the footer), OCT+ held deletes, OCT- closes the settings */
#ifdef CONFIG_SYS_MENU

#define MSET_ROW_H 20u
#define MSET_ROWS_MAX 12u

static struct {
    uint8_t tab;
    uint8_t row;
    uint8_t req;                        /* tab + 1 asked for by the REST API, 0: none */
} mset;

/* The body is drawn from a flat list of entries (rows, rules, captions) that the
 * builders below fill; `row[r]` maps the selectable row r to its entry. */
#define MSET_NE 24u
#define MSET_LIST_Y 22
#define MSET_LIST_H 170
#define MSET_H_ROW  20
#define MSET_H_RULE 8
#define MSET_H_CAP  14

enum { ME_ROW, ME_RULE, ME_CAP };

typedef struct {
    char     name[28], val[20];
    uint16_t vcol;                      /* value colour, 0: the default */
    uint8_t  kind, sw, small, pal;      /* sw: 0 none, 1 off, 2 on */
} mset_ent_t;

static struct {
    mset_ent_t e[MSET_NE];
    uint32_t   ne;
    uint8_t    row[MSET_ROWS_MAX];      /* entry of selectable row r */
    uint8_t    cur;                     /* entry that is selected, 0xFF: none */
    const sys_menu_item_t *it[MSET_ROWS_MAX];
    uint32_t   nrows;
    int32_t    scroll;
#ifdef CONFIG_SYS_MENU_NETWORK
    uint8_t    net[4];
#endif
} lvt_set;

static void mset_cpy(char *d, uint32_t n, const char *s)
{
    cv_strncpy(d, s ? s : "", n - 1u);
    d[n - 1u] = 0;
}

static uint32_t mset_ent_add(uint8_t kind, const char *name)
{
    mset_ent_t *e;
    if (lvt_set.ne >= MSET_NE)
        return MSET_NE - 1u;
    e = &lvt_set.e[lvt_set.ne];
    memset(e, 0, sizeof *e);
    e->kind = kind;
    mset_cpy(e->name, sizeof e->name, name);
    return lvt_set.ne++;
}

static int32_t mset_ent_h(const mset_ent_t *e)
{
    return e->kind == ME_ROW ? MSET_H_ROW : e->kind == ME_RULE ? MSET_H_RULE : MSET_H_CAP;
}

/* keep entry i inside the list area */
static void mset_scroll_to(uint32_t i)
{
    int32_t y = 0, h;
    uint32_t k;
    for (k = 0; k < i && k < lvt_set.ne; k++)
        y += mset_ent_h(&lvt_set.e[k]);
    h = i < lvt_set.ne ? mset_ent_h(&lvt_set.e[i]) : 0;
    if (y < lvt_set.scroll)
        lvt_set.scroll = y;
    if (y + h > lvt_set.scroll + MSET_LIST_H)
        lvt_set.scroll = y + h - MSET_LIST_H;
    if (lvt_set.scroll < 0)
        lvt_set.scroll = 0;
}

static uint32_t mset_tab_count(uint32_t tab)
{
    uint32_t n = 0, i;
    for (i = 0; i < SYS_MENU_COUNT; i++)
        if (SYS_MENU[i].tab == tab) n++;
    return n;
}

static int mset_tab_visible(uint32_t tab)
{
    if (mset_tab_count(tab) > 0) return 1;
    if (tab == SMTAB_DISPLAY) return 1;
#ifdef CONFIG_DOCK
    if (tab == SMTAB_INSTR) return 1;
#endif
#ifdef CONFIG_SYS_MENU_NETWORK
    if (tab == SMTAB_NETWORK) return 1;
#endif
    return 0;
}

static uint32_t mset_extra(void) { return mset.tab == SMTAB_DISPLAY ? 1u : 0u; }
static uint32_t mset_nrows(void) { return mset_extra() + mset_tab_count(mset.tab); }

static const sys_menu_item_t *mset_item(uint32_t row)   /* 0: PALETTE, or none */
{
    uint32_t n = 0, i;
    if (row < mset_extra())
        return 0;
    row -= mset_extra();
    for (i = 0; i < SYS_MENU_COUNT; i++)
        if (SYS_MENU[i].tab == mset.tab && n++ == row)
            return &SYS_MENU[i];
    return 0;
}

static int mset_is_switch(const sys_menu_item_t *it)
{
    return it->n_values == 2u && it->values == SM_ONOFF;
}

/* ----------------------------------------------------------------- rows --- */
static uint32_t mset_row_new(const char *name)
{
    return mset_ent_add(ME_ROW, name);
}

static void mset_theme_row(void)
{
    uint32_t e = mset_row_new("PALETTE");
    lvt_set.e[e].pal = 1;               /* swatches and name are drawn live */
    lvt_set.row[0] = (uint8_t)e;
    lvt_set.it[0] = 0;
}

static void mset_item_row(uint32_t r, const sys_menu_item_t *it)
{
    uint32_t e = mset_row_new(it->name);
    lvt_set.e[e].sw = mset_is_switch(it) ? 1u : 0u;   /* shows the value; OCT+/OCT- change it */
    lvt_set.row[r] = (uint8_t)e;
    lvt_set.it[r] = it;
}

#ifdef CONFIG_SYS_MENU_NETWORK
static const char *const MSET_NET_NAMES[4] = { "LINK", "IP", "GATEWAY", "DNS" };

static void mset_net_rows(void)
{
    uint32_t i;
    mset_ent_add(ME_RULE, "");
    for (i = 0; i < 4u; i++)
        lvt_set.net[i] = (uint8_t)mset_row_new(MSET_NET_NAMES[i]);
}

static void mset_ip_text(uint32_t e, uint32_t ip)
{
    char b[16];
    if (!ip) {
        mset_cpy(lvt_set.e[e].val, sizeof lvt_set.e[e].val, "-");
        return;
    }
    cv_snprintf(b, sizeof b, "%u.%u.%u.%u", (unsigned)(ip & 255u), (unsigned)((ip >> 8) & 255u),
                (unsigned)((ip >> 16) & 255u), (unsigned)(ip >> 24));
    mset_cpy(lvt_set.e[e].val, sizeof lvt_set.e[e].val, b);
}

static void mset_net_show(void)
{
    net_data_t d;
    net_read(&d);
    mset_cpy(lvt_set.e[lvt_set.net[0]].val, sizeof lvt_set.e[0].val, d.link);
    lvt_set.e[lvt_set.net[0]].vcol = d.connected ? lvt_pal.primary : lvt_pal.dim;
    mset_ip_text(lvt_set.net[1], d.ip);
    mset_ip_text(lvt_set.net[2], d.gw);
    mset_ip_text(lvt_set.net[3], d.dns);
}
#endif

#ifdef CONFIG_DOCK
/* ---------------------------------------------------- INSTR (CONFIG_DOCK) --- */
static lvt_list_t minstr_list;
static uint8_t    minstr_open;

/* dock_install's progress, drawn at once: the install blocks the UI task until it is done */
static void minstr_progress(const char *what, uint32_t pct)
{
    static char b[48];
    cv_snprintf(b, sizeof b, "%s %u%%", what, (unsigned)pct);
    lvt_footer("", b, "");
    cv_begin(CV_W, LVT_FOOT_H, lvt_pal.surf);
    cv_draw_footer();
    cv_blit(0, CV_H - LVT_FOOT_H);
    cv_swap_buf();
}

static void minstr_enter(void)
{
    lvt_list_init(&minstr_list, &LIST_INSTR, ENC_ALGO);
    /* the list rows are drawn by list.c (canvas port pending) */
    minstr_list.cursor = dock_cur == DOCK_NONE ? 0 : dock_cur + 1u;
    dock_progress = minstr_progress;
    lvt_list_open(&minstr_list);
    minstr_open = 1;
}

static void minstr_leave(void)
{
    if (!minstr_open)
        return;
    minstr_open = 0;
    dock_progress = 0;
    lvt_list_close(&minstr_list);
}
#endif

#ifdef CONFIG_OTA_HTTP
/* ---------------------------------------------------- OTA release list --- */
static lvt_list_t mota_list;
static uint8_t    mota_open;

static void mota_enter(void)
{
    lvt_set.ne = 0;
    lvt_list_init(&mota_list, &LIST_OTA, ENC_ALGO);
    lvt_list_open(&mota_list);
    mota_open = 1;
}

static void mota_leave(void)
{
    if (!mota_open)
        return;
    mota_open = 0;
    lvt_list_close(&mota_list);
    if (ota_http_busy())
        ota_http_cancel();
}
#endif

#if defined(CONFIG_SYS_MENU_HARDWARE) && defined(CONFIG_WIFI)
/* ---------------------------------------------------- WIFI settings --- */
/* States: 0 = tab view (shows "WIFI SETTINGS >" row),
 *         1 = WiFi Settings (current AP + scan list),
 *         2 = AP Detail (SSID read-only, PASSWORD >, CONNECT) */
static uint8_t mwifi_open;
static uint8_t mwifi_ap_row;
static uint8_t mwifi_detail_row;
static uint8_t mwifi_settings_row;        /* row index of "WIFI SETTINGS" in the tab, or 0xFF */
static char    mwifi_edit_ssid[33];

#define MWIFI_MAX_ROWS 10u
static uint8_t   mwifi_rows[MWIFI_MAX_ROWS];    /* entry of each selectable row */
static uint32_t  mwifi_nrows;

static uint8_t mwifi_strength(int8_t rssi)
{
    if (rssi >= -50) return 4;
    if (rssi >= -60) return 3;
    if (rssi >= -70) return 2;
    if (rssi >= -80) return 1;
    return 0;
}

static void mwifi_on_pass_done(const char *buf, uint8_t confirmed)
{
    if (confirmed) {
        uint32_t i = 0;
        while (buf[i] && i < 63u) { sys_settings.wifi_pass[i] = buf[i]; i++; }
        sys_settings.wifi_pass[i] = '\0';
        sys_settings_dirty = 1;
    }
}

static void mwifi_reconnect(void)
{
    if (sys_settings.wifi_on && sys_settings.wifi_ssid[0]) {
#if defined(CONFIG_SYS_MENU_HARDWARE) && !defined(CONFIG_WIFI_AUTOJOIN)
        wifi_settings_tried = 1;
#endif
        wifi_disconnect();
        wifi_connect(sys_settings.wifi_ssid, sys_settings.wifi_pass[0] ? sys_settings.wifi_pass : 0);
    }
}

static void mwifi_mask_pass(char *masked, uint32_t n)
{
    uint32_t plen = 0, i;
    const char *p = sys_settings.wifi_pass;
    while (*p++) plen++;
    if (plen > 0) {
        if (plen > 6u) plen = 6u;
        for (i = 0; i < plen && i + 1u < n; i++) masked[i] = '*';
        masked[i] = 0;
    } else {
        mset_cpy(masked, n, ">");
    }
}

/* ---- state 2: AP detail ---- */
static void mwifi_detail_build(void)
{
    uint32_t e;
    lvt_set.ne = 0;
    lvt_set.scroll = 0;
    mwifi_nrows = 0;
    mwifi_detail_row = 0;

    e = mset_row_new("SSID");
    mset_cpy(lvt_set.e[e].val, sizeof lvt_set.e[e].val, mwifi_edit_ssid);
    mwifi_rows[0] = (uint8_t)e;

    e = mset_row_new("PASSWORD");
    lvt_set.e[e].small = 1;
    mwifi_mask_pass(lvt_set.e[e].val, sizeof lvt_set.e[e].val);
    mwifi_rows[1] = (uint8_t)e;

    mset_ent_add(ME_RULE, "");
    e = mset_row_new("STATUS");
    mwifi_rows[2] = (uint8_t)e;
    mwifi_nrows = 3;

    mwifi_open = 2;
}

static void mwifi_detail_show(void)
{
    mwifi_mask_pass(lvt_set.e[mwifi_rows[1]].val, sizeof lvt_set.e[0].val);
    lvt_set.cur = mwifi_rows[mwifi_detail_row < mwifi_nrows ? mwifi_detail_row : 0];

    {
        mset_ent_t *v = &lvt_set.e[mwifi_rows[2]];
        int st = wifi_get_state();
        const char *s = "IDLE";
        if (st == WIFI_STATE_CONNECTED)  s = "CONNECTED";
        else if (st == WIFI_STATE_WPA)   s = "AUTH";
        else if (st == WIFI_STATE_ASSOC) s = "ASSOC";
        else if (st == WIFI_STATE_SCANNING) s = "SCANNING";
        else if (st == WIFI_STATE_OFF)   s = "OFF";
        mset_cpy(v->val, sizeof v->val, s);
        v->vcol = st == WIFI_STATE_CONNECTED ? lvt_pal.primary : lvt_pal.dim;
    }

    if (mwifi_detail_row == 1)
        lvt_footer("BACK", "", "EDIT");
    else if (mwifi_detail_row == 0)
        lvt_footer("BACK", "", "CONNECT");
    else
        lvt_footer("BACK", "", "");
}

/* ---- state 1: WiFi Settings (current AP + scan list) ---- */
static void mwifi_settings_build(void)
{
    uint32_t i, r = 0, e;
    lvt_set.ne = 0;
    lvt_set.scroll = 0;
    mwifi_nrows = 0;
    mwifi_ap_row = 0;

    e = mset_row_new(sys_settings.wifi_ssid[0] ? sys_settings.wifi_ssid : "(no AP)");
    lvt_set.e[e].small = 1;
    mwifi_rows[r++] = (uint8_t)e;

    if (wifi_bss_count > 0) {
        mset_ent_add(ME_RULE, "");
        mset_ent_add(ME_CAP, "NEARBY");
        for (i = 0; i < wifi_bss_count && r < MWIFI_MAX_ROWS; i++) {
            struct wifi_bss *b = &wifi_bss_table[i];
            if (!b->in_use) continue;
            if (sys_settings.wifi_ssid[0]) {
                uint32_t j = 0;
                int same = 1;
                while (j < 32u && sys_settings.wifi_ssid[j] && b->ssid[j]) {
                    if (sys_settings.wifi_ssid[j] != b->ssid[j]) { same = 0; break; }
                    j++;
                }
                if (same && !sys_settings.wifi_ssid[j] && !b->ssid[j]) continue;
            }
            {
                static const char *const BARS[5] = { "|", "||", "|||", "||||", "|||||" };
                uint8_t st = mwifi_strength(b->rssi);
                e = mset_row_new(b->ssid);
                lvt_set.e[e].small = 1;
                mset_cpy(lvt_set.e[e].val, sizeof lvt_set.e[e].val, BARS[st]);
                lvt_set.e[e].vcol = cv_mix(lvt_pal.bg, lvt_pal.text, 20 + 20 * (int32_t)st);
                mwifi_rows[r++] = (uint8_t)e;
            }
        }
    } else {
        mset_ent_add(ME_RULE, "");
        mset_ent_add(ME_CAP, wifi_get_state() == WIFI_STATE_OFF ? "WIFI OFF" : "SCANNING...");
    }

    mwifi_nrows = r;
    mwifi_open = 1;
}

static void mwifi_settings_show(void)
{
    mset_ent_t *v = &lvt_set.e[mwifi_rows[0]];
    lvt_set.cur = mwifi_rows[mwifi_ap_row < mwifi_nrows ? mwifi_ap_row : 0];

    {
        wifi_state_t ws = wifi_get_state();
        const char *s = ">";
        if (!sys_settings.wifi_ssid[0]) s = ">";
        else if (ws == WIFI_STATE_CONNECTED) s = "OK";
        else if (ws >= WIFI_STATE_AUTH) s = "...";
        else s = "X";
        mset_cpy(v->val, sizeof v->val, s);
    }

    lvt_footer("BACK", "", "SELECT");
}

static const char *mwifi_ssid_for_row(uint32_t row)
{
    if (row == 0)
        return sys_settings.wifi_ssid;
    {
        uint32_t i, r = 1;
        for (i = 0; i < wifi_bss_count; i++) {
            struct wifi_bss *e = &wifi_bss_table[i];
            if (!e->in_use) continue;
            if (sys_settings.wifi_ssid[0]) {
                uint32_t j = 0;
                int same = 1;
                while (j < 32u && sys_settings.wifi_ssid[j] && e->ssid[j]) {
                    if (sys_settings.wifi_ssid[j] != e->ssid[j]) { same = 0; break; }
                    j++;
                }
                if (same && !sys_settings.wifi_ssid[j] && !e->ssid[j]) continue;
            }
            if (r == row) return e->ssid;
            r++;
        }
    }
    return "";
}

static void mwifi_enter(void)
{
    mwifi_settings_build();
}

static void mwifi_leave(void)
{
    if (!mwifi_open) return;
    mwifi_open = 0;
}

static int mwifi_is_wifi_item(const sys_menu_item_t *it)
{
    return it && it->get == sm_wifi_on_get;
}
#endif /* CONFIG_SYS_MENU_HARDWARE && CONFIG_WIFI */

/* the tab's rows, made again when the tab changes */
static void mset_build(void)
{
    uint32_t r, n = mset_nrows();
#ifdef CONFIG_DOCK
    minstr_leave();
#endif
#ifdef CONFIG_OTA_HTTP
    mota_leave();
#endif
#if defined(CONFIG_SYS_MENU_HARDWARE) && defined(CONFIG_WIFI)
    mwifi_leave();
    mwifi_settings_row = 0xFF;
#endif
    lvt_set.ne = 0;
    lvt_set.nrows = 0;
    lvt_set.scroll = 0;
    lvt_set.cur = 0xFF;
#ifdef CONFIG_DOCK
    if (mset.tab == SMTAB_INSTR) {
        minstr_enter();
        return;
    }
#endif
    for (r = 0; r < n && r < MSET_ROWS_MAX; r++) {
        const sys_menu_item_t *it = mset_item(r);
        if (it)
            mset_item_row(r, it);
        else
            mset_theme_row();
        lvt_set.nrows = r + 1u;
#if defined(CONFIG_SYS_MENU_HARDWARE) && defined(CONFIG_WIFI)
        if (it && mwifi_is_wifi_item(it) && r + 1u < MSET_ROWS_MAX) {
            uint32_t e;
            r++;
            e = mset_row_new("WIFI SETTINGS");
            mset_cpy(lvt_set.e[e].val, sizeof lvt_set.e[e].val, ">");
            lvt_set.row[r] = (uint8_t)e;
            lvt_set.it[r] = 0;
            mwifi_settings_row = (uint8_t)r;
            lvt_set.nrows = r + 1u;
        }
#endif
    }
#ifdef CONFIG_SYS_MENU_NETWORK
    if (mset.tab == SMTAB_NETWORK)
        mset_net_rows();
#endif
#ifdef CONFIG_SYS_MENU_NETWORK
    if (n == 0 && mset.tab != SMTAB_NETWORK)
#else
    if (n == 0)
#endif
        mset_ent_add(ME_CAP, "(no items)");
    if (mset.row >= lvt_set.nrows)
        mset.row = 0;
}

/* every frame: the values (a setting may change behind the page), the selection, the footer */
static void mset_show(void)
{
    uint32_t r;
    const sys_menu_item_t *fi = 0;
#ifdef CONFIG_DOCK
    if (mset.tab == SMTAB_INSTR) {
        lvt_list_poll(&minstr_list);
        lvt_footer("", "", "");
        return;
    }
#endif
#ifdef CONFIG_OTA_HTTP
    if (!mota_open && ota.state == OTA_SHOW_LIST && ota.n_releases > 0)
        mota_enter();
    if (mota_open) {
        lvt_list_poll(&mota_list);
        lvt_footer("", "", "");
        return;
    }
#endif
#if defined(CONFIG_SYS_MENU_HARDWARE) && defined(CONFIG_WIFI)
    if (mwifi_open == 2) {
        mwifi_detail_show();
        mset_scroll_to(lvt_set.cur);
        return;
    }
    if (mwifi_open == 1) {
        mwifi_settings_show();
        mset_scroll_to(lvt_set.cur);
        return;
    }
#endif
    lvt_set.cur = mset.row < lvt_set.nrows ? lvt_set.row[mset.row] : 0xFF;
    for (r = 0; r < lvt_set.nrows; r++) {
        const sys_menu_item_t *it = lvt_set.it[r];
        mset_ent_t *e = &lvt_set.e[lvt_set.row[r]];
        if (!it)
            continue;
        {
            uint32_t v = it->get();
            if (v >= it->n_values)
                v = 0;
            mset_cpy(e->val, sizeof e->val, it->n_values ? it->values[v] : "");
            if (e->sw)
                e->sw = v != 0 ? 2u : 1u;
        }
        if (r == mset.row)
            fi = it;
    }
    if (lvt_set.cur != 0xFF)
        mset_scroll_to(lvt_set.cur);
#ifdef CONFIG_SYS_MENU_NETWORK
    if (mset.tab == SMTAB_NETWORK)
        mset_net_show();
#endif
    if (mset.tab == SMTAB_DISPLAY && mset.row == 0) {
        uint32_t n = UI_NPALETTES;
        lvt_footer(UI_PALETTES[(lvt_pal.idx + n - 1u) % n].name, "", UI_PALETTES[(lvt_pal.idx + 1u) % n].name);
    }
#if defined(CONFIG_SYS_MENU_HARDWARE) && defined(CONFIG_WIFI)
    else if (mset.row == mwifi_settings_row && mwifi_settings_row != 0xFF) {
        lvt_footer("", "", "OPEN >");
    }
#endif
    else if (fi && fi->n_values > 1u) {
        uint32_t v = fi->get() % fi->n_values;
        lvt_footer(fi->values[(v + fi->n_values - 1u) % fi->n_values], "", fi->values[(v + 1u) % fi->n_values]);
    } else {
        lvt_footer("", "", "");
    }
}

static void mset_select(uint32_t row)
{
    mset.row = (uint8_t)row;
}

/* ----------------------------------------------------------------- draw --- */
static void mset_draw_tab_strip(int32_t oy)
{
    int32_t x = 4, sx = 0, t;
    int32_t tx[SMTAB_COUNT], tw[SMTAB_COUNT];
    for (t = 0; t < (int32_t)SMTAB_COUNT; t++) {
        tx[t] = x;
        tw[t] = 0;
        if (!mset_tab_visible((uint32_t)t))
            continue;
        tw[t] = cv_text_width(&cv_font_10, SMTAB_NAME[t]) + 10;
        x += tw[t] + 2;
    }
    if (tx[mset.tab] + tw[mset.tab] > (int32_t)CV_W - 4)
        sx = tx[mset.tab] + tw[mset.tab] - ((int32_t)CV_W - 4);
    for (t = 0; t < (int32_t)SMTAB_COUNT; t++) {
        uint16_t bg = lvt_pal.bg;
        if (!tw[t])
            continue;
        if (t == (int32_t)mset.tab) {
            bg = cv_mix(lvt_pal.surf, lvt_pal.text, UI_RAISE_PCT);
            cv_rrect(tx[t] - sx, oy + 1, tw[t], 18, 3, bg, lvt_pal.bg);
        }
        cv_text_draw(tx[t] - sx + 5, oy + 5, &cv_font_10,
                     t == (int32_t)mset.tab ? lvt_pal.text : lvt_pal.dim, bg, SMTAB_NAME[t]);
    }
    lvt_rule_draw(oy + 20);
}

static void mset_draw_ent(const mset_ent_t *e, int32_t ey, int32_t oy, int sel)
{
    uint16_t bg = sel ? cv_mix(lvt_pal.surf, lvt_pal.text, UI_RAISE_PCT) : lvt_pal.bg;
    int32_t y = ey + oy, vr = (int32_t)CV_W - 8;
    if (e->kind == ME_RULE) {
        lvt_rule_draw(y + MSET_H_RULE / 2);
        return;
    }
    if (e->kind == ME_CAP) {
        lvt_caption_draw(8, y + 2, e->name);
        return;
    }
    if (sel)
        cv_rrect(2, y, (int32_t)CV_W - 4, MSET_H_ROW, 4, bg, lvt_pal.bg);
    if (e->sw) {
        int32_t sx = vr - 30, on = e->sw == 2;
        uint16_t tr = on ? 0x362bu : lvt_pal.line;
        cv_rrect(sx, y + 3, 30, 14, 7, tr, bg);
        if (!on)
            cv_rrect(sx + 1, y + 4, 28, 12, 6, bg, tr);
        int32_t tx = on ? sx + 17 : sx + 2;
        if (on) {
            cv_rrect(tx, y + 5, 10, 10, 5, 0xffffu, tr);
        } else {
            cv_rrect(tx, y + 5, 10, 10, 5, lvt_pal.line, bg);
            cv_rrect(tx + 1, y + 6, 8, 8, 4, 0xffffu, lvt_pal.line);
        }
        vr = sx - 6;
    }
    if (e->pal) {
        uint32_t k;
        int32_t nw = cv_text_width(&cv_font_10, UI_PALETTES[lvt_pal.idx].name);
        for (k = 0; k < 4u; k++)
            cv_rrect(vr - nw - 6 - (int32_t)(4u - k) * 11, y + 6, 8, 8, 2, lvt_pal.trk_c[k], bg);
        cv_text_aligned(vr - nw, y + 5, nw, &cv_font_10, lvt_pal.text, bg,
                        UI_PALETTES[lvt_pal.idx].name, CV_ALIGN_RIGHT);
    } else if (e->val[0] && !e->sw) {
        int32_t vw = cv_text_width(&cv_font_10, e->val);
        cv_text_aligned(vr - vw, y + 5, vw, &cv_font_10, e->vcol ? e->vcol : lvt_pal.text, bg,
                        e->val, CV_ALIGN_RIGHT);
    }
    cv_text_draw(8, y + (e->small ? 5 : 3), e->small ? &cv_font_10 : &cv_font_14,
                 sel ? lvt_pal.text : lvt_pal.dim, bg, e->name);
}

static void mset_draw(void)
{
    uint32_t s, i;
    for (s = 0; s < 8u; s++) {
        int32_t y0 = (int32_t)(s * CV_STRIP_H), ey = MSET_LIST_Y - lvt_set.scroll;
        cv_begin(CV_W, CV_STRIP_H, lvt_pal.bg);
        mset_draw_tab_strip(-y0);
        for (i = 0; i < lvt_set.ne; i++) {
            const mset_ent_t *e = &lvt_set.e[i];
            int32_t h = mset_ent_h(e);
            if (ey >= MSET_LIST_Y && ey + h > y0 && ey < y0 + (int32_t)CV_STRIP_H)
                mset_draw_ent(e, ey, -y0, i == lvt_set.cur);
            ey += h;
        }
        /* TODO(list.c canvas port): INSTR / OTA lists draw their rows from MSET_LIST_Y */
        cv_blit(0, LVT_BODY_Y + s * CV_STRIP_H);
        cv_swap_buf();
    }
}

/* ------------------------------------------------------------- controls --- */
static void mset_next_tab(int32_t dir)
{
    int32_t t = (int32_t)mset.tab;
    uint32_t tries = SMTAB_COUNT;
    do {
        t += dir > 0 ? 1 : -1;
        if (t < 0) t = SMTAB_COUNT - 1;
        if (t >= (int32_t)SMTAB_COUNT) t = 0;
    } while (!mset_tab_visible((uint32_t)t) && --tries);
    mset.tab = (uint8_t)t;
    mset.row = 0;
    mset_build();
}

static void mset_step_value(int32_t dir)
{
    const sys_menu_item_t *it;
    if (mset.tab == SMTAB_DISPLAY && mset.row == 0) {   /* PALETTE: the next palette */
        uint32_t n = UI_NPALETTES;
        lvt_pal_set((lvt_pal.idx + (dir > 0 ? 1u : n - 1u)) % n);
        lvt_pal_apply();
        sys_settings.ui_pal = (uint8_t)lvt_pal_to_stored(lvt_pal.idx);
        sys_settings_dirty = 1;
        return;
    }
    it = mset_item(mset.row);
    if (it && it->n_values > 0) {
        uint8_t v = it->get();
        if (dir > 0)
            v = (uint8_t)((v + 1u) % it->n_values);
        else
            v = v > 0 ? (uint8_t)(v - 1u) : (uint8_t)(it->n_values - 1u);
        it->set(v);
    }
}

static int settings_select(int32_t clicks)
{
    if (clicks)
        mset_next_tab(clicks);
    return 1;
}

static int settings_algo(int32_t clicks)
{
    int32_t r = (int32_t)mset.row + clicks, n = (int32_t)lvt_set.nrows;
#ifdef CONFIG_DOCK
    if (mset.tab == SMTAB_INSTR)
        return lvt_list_input(&minstr_list, ENC_ALGO, clicks);
#endif
#ifdef CONFIG_OTA_HTTP
    if (mota_open)
        return lvt_list_input(&mota_list, ENC_ALGO, clicks);
#endif
#if defined(CONFIG_SYS_MENU_HARDWARE) && defined(CONFIG_WIFI)
    if (mwifi_open == 2) {
        int32_t dr = (int32_t)mwifi_detail_row + clicks;
        if (dr < 0) dr = 0;
        if (dr >= (int32_t)mwifi_nrows) dr = (int32_t)(mwifi_nrows - 1u);
        mwifi_detail_row = (uint8_t)dr;
        return 1;
    }
    if (mwifi_open == 1) {
        int32_t ar = (int32_t)mwifi_ap_row + clicks;
        if (ar < 0) ar = 0;
        if (ar >= (int32_t)mwifi_nrows) ar = (int32_t)(mwifi_nrows - 1u);
        mwifi_ap_row = (uint8_t)ar;
        return 1;
    }
#endif
    if (r < 0) r = 0;
    if (n > 0 && r >= n) r = n - 1;
    mset_select((uint32_t)r);
    return 1;
}

static const ctl_slot_t SETTINGS_CONTROLS[] = {
    { ENC_SELECT, P_COUNT, 0, 0, 1, 0, "TAB", settings_select },
    { ENC_ALGO,   P_COUNT, 0, 0, 1, 0, "ROW", settings_algo },
};

static int settings_button(uint32_t id, uint32_t down)
{
#ifdef CONFIG_DOCK
    if (mset.tab == SMTAB_INSTR && (id == BTN_OCTUP || id == BTN_OCTDN)) {
        if (lvt_list_button(&minstr_list, id, down))
            return 1;
        if (id == BTN_OCTDN && !down) {         /* short-: nothing to go up to, settings close */
            nav_open_view(VIEW_HOME);
            return 1;
        }
        return 0;
    }
#endif
#ifdef CONFIG_OTA_HTTP
    if (mota_open && (id == BTN_OCTUP || id == BTN_OCTDN)) {
        if (lvt_list_button(&mota_list, id, down))
            return 1;
        if (id == BTN_OCTDN && !down) {
            mota_leave();
            mset_build();
            return 1;
        }
        return 0;
    }
#endif
#if defined(CONFIG_SYS_MENU_HARDWARE) && defined(CONFIG_WIFI)
    if (mwifi_open == 2 && (id == BTN_OCTUP || id == BTN_OCTDN)) {
        if (!down) return 1;
        if (id == BTN_OCTDN) {
            mwifi_settings_build();
            return 1;
        }
        if (id == BTN_OCTUP) {
            if (mwifi_detail_row == 0) {
                uint32_t ci = 0;
                while (mwifi_edit_ssid[ci] && ci < 32u) {
                    sys_settings.wifi_ssid[ci] = mwifi_edit_ssid[ci]; ci++;
                }
                sys_settings.wifi_ssid[ci] = '\0';
                sys_settings_dirty = 1;
                toast_status("CONNECTING...");
                mwifi_reconnect();
                return 1;
            }
            if (mwifi_detail_row == 1) {
                kbd_text_start("PASSWORD", sys_settings.wifi_pass, 63, 1, mwifi_on_pass_done);
                return 1;
            }
        }
        return 1;
    }
    if (mwifi_open == 1 && (id == BTN_OCTUP || id == BTN_OCTDN)) {
        if (!down) return 1;
        if (id == BTN_OCTDN) {
            mwifi_leave();
            mset_build();
            return 1;
        }
        if (id == BTN_OCTUP) {
            const char *ssid = mwifi_ssid_for_row(mwifi_ap_row);
            uint32_t si = 0;
            while (ssid[si] && si < 32u) { mwifi_edit_ssid[si] = ssid[si]; si++; }
            mwifi_edit_ssid[si] = '\0';
            mwifi_detail_build();
            return 1;
        }
    }
#endif
    if (!down) return 0;
    if (id == BTN_OCTUP) {
#if defined(CONFIG_SYS_MENU_HARDWARE) && defined(CONFIG_WIFI)
        if (mset.row == mwifi_settings_row && mwifi_settings_row != 0xFF) {
            mwifi_enter();
            return 1;
        }
#endif
        mset_step_value(1);
        return 1;
    }
    if (id == BTN_OCTDN) {
        mset_step_value(-1);
        return 1;
    }
    return 0;
}

/* ----------------------------------------------------------------- page --- */
static void settings_take_req(void)
{
    uint32_t t = mset.req;
    mset.req = 0;
    if (t && t - 1u < SMTAB_COUNT && mset_tab_visible(t - 1u)) {
        mset.tab = (uint8_t)(t - 1u);
        mset.row = 0;
        mset_build();
    }
}

static void settings_enter(void)
{
    uint32_t t;

    mset.tab = SMTAB_COUNT;
    for (t = 0; t < SMTAB_COUNT; t++) {
        if (!mset_tab_visible(t))
            continue;
        if (mset.tab == SMTAB_COUNT)
            mset.tab = (uint8_t)t;      /* the first tab there is */
    }
    if (mset.tab == SMTAB_COUNT)
        mset.tab = SMTAB_DISPLAY;

    mset.row = 0;
    mset_build();
    settings_take_req();
    mset_show();
}

static void settings_status(void)
{
    if (mset.req)
        settings_take_req();
    mset_show();
}

static void settings_leave(void)
{
#ifdef CONFIG_DOCK
    minstr_leave();
#endif
#ifdef CONFIG_OTA_HTTP
    mota_leave();
#endif
#if defined(CONFIG_SYS_MENU_HARDWARE) && defined(CONFIG_WIFI)
    mwifi_leave();
#endif
}

static const modd_page_t PAGE_SETTINGS = {
    .name   = "MENU",
    .title  = "Settings",
    .view   = VIEW_SETTINGS,
    .flags  = PAGEF_SYSTEM,
    .enter  = settings_enter,
    .leave  = settings_leave,
    .status = settings_status,
    .draw   = mset_draw,
    .controls  = SETTINGS_CONTROLS,
    .ncontrols = 2,
    .button = settings_button,
    .help_text =
        "SELECT  Switch tab\n"
        "ALGO    Select row\n"
        "OCT+    Value up\n"
        "OCT-    Value down",
};

#endif /* CONFIG_SYS_MENU */
