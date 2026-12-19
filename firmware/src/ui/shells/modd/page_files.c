// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Dmitry Kireev (@DimmKirr)
/* FILES: the USB disk's files on the list widget (list.c) over
 * the source LIST_UDISK (udisk/udisk.c, contract
 * modd_list.h). The disk is needed while the page is open (the source's open and close).
 *
 *   head    "USB DISK" and the folder on screen
 *   list    8 rows and the status line
 *   state   "USB Disk Off" / "SETTINGS HW: DISK", or "No USB Disk" / "OTG:HOST" while
 *           nothing is mounted
 *   footer  BACK, the disk's state (OFF, FAT32, ERR, WAIT, SCAN, ---), OPEN
 *
 * ALGO moves the cursor, OCT+ opens a folder, OCT- goes up and, at
 * the top, back HOME; SELECT goes on to DISK. */

static struct {
    lvt_list_t list;
    char      path[48], state[20], state_sub[20];
    uint8_t   mounted;
    uint32_t  disk;                     /* enabled, mounted, host active: what the page shows */
} lvt_files;

static uint32_t lvt_files_disk(void)
{
    return (uint32_t)udisk_is_enabled() | (uint32_t)(udisk_is_mounted() ? 2u : 0u) |
           (uint32_t)(udisk_active ? 4u : 0u) | ((uint32_t)uhost.state << 8);
}

static void lvt_files_show(void)
{
    int mounted = udisk_is_mounted();
    const char *mid = "---";
    lvt_files.mounted = mounted ? 1 : 0;
    if (mounted) {
        const char *p = LIST_UDISK.title ? LIST_UDISK.title() : "/";
        cv_strncpy(lvt_files.path, p, sizeof lvt_files.path - 1u);
        lvt_files.path[sizeof lvt_files.path - 1u] = 0;
    } else {
        cv_strcpy(lvt_files.state, !udisk_is_enabled() ? "USB Disk Off" : "No USB Disk");
        cv_strcpy(lvt_files.state_sub, !udisk_is_enabled() ? "SETTINGS HW: DISK"
               : udisk_active ? "OTG:HOST" : "OTG:DEVICE");
    }
    if (!udisk_is_enabled()) mid = "OFF";
    else if (mounted) mid = "FAT32";
    else if (uhost.state == UHOST_ERROR) mid = "ERR";
    else if (uhost.state == UHOST_ATTACHED) mid = "WAIT";
    else if (udisk_active) mid = "SCAN";
    lvt_footer("BACK", mid, "OPEN");
}

#define LVT_FILES_LIST_Y 28     /* body y where the list's rows start (list.c draws them) */

static void lvt_files_draw(void)
{
    uint32_t s;
    for (s = 0; s < 8u; s++) {
        int32_t oy = -(int32_t)(s * CV_STRIP_H);
        cv_begin(CV_W, CV_STRIP_H, lvt_pal.bg);
        if (lvt_files.mounted) {
            cv_text_draw(4, oy + 3, &cv_font_10, lvt_pal.accent, lvt_pal.bg, "USB DISK");
            cv_text_draw(4, oy + 15, &cv_font_10, lvt_pal.text, lvt_pal.bg, lvt_files.path);
            lvt_rule_draw(oy + LVT_FILES_LIST_Y - 2);
            /* TODO(list.c canvas port): the list's 8 rows draw from LVT_FILES_LIST_Y */
        } else {
            cv_text_aligned(0, oy + 52, (int32_t)CV_W, &cv_font_14, lvt_pal.dim, lvt_pal.bg,
                            lvt_files.state, CV_ALIGN_CENTER);
            cv_text_aligned(0, oy + 74, (int32_t)CV_W, &cv_font_10, lvt_pal.mid, lvt_pal.bg,
                            lvt_files.state_sub, CV_ALIGN_CENTER);
        }
        cv_blit(0, LVT_BODY_Y + s * CV_STRIP_H);
        cv_swap_buf();
    }
}

static void lvt_files_enter(void)
{
    lvt_list_init(&lvt_files.list, &LIST_UDISK, ENC_ALGO);
    lvt_list_open(&lvt_files.list);
    lvt_files.disk = lvt_files_disk();
    lvt_files_show();
}

static void lvt_files_leave(void)
{
    lvt_list_close(&lvt_files.list);
}

static void lvt_files_status(void)
{
    uint32_t disk = lvt_files_disk();
    if (disk != lvt_files.disk) {
        lvt_files.disk = disk;
        lvt_files.list.dirty = 1;
        lvt_files_show();
    }
    if (lvt_files.list.dirty)
        lvt_files_show();               /* the path follows a folder change */
    lvt_list_poll(&lvt_files.list);
}

static int lvt_files_algo(int32_t clicks)
{
    if (!udisk_is_mounted())
        return 0;
    return lvt_list_input(&lvt_files.list, ENC_ALGO, clicks);
}

/* SELECT goes on to the next page (what the shell does for an unclaimed SELECT) */
static int lvt_files_select(int32_t clicks)
{
    if (clicks)
        nav_cycle(clicks > 0 ? 1 : -1);
    return 0;
}

static const ctl_slot_t FILES_CONTROLS[] = {
    { ENC_SELECT, P_COUNT, 0, 0, 1, 0, "PAGE", lvt_files_select },
    { ENC_ALGO,   P_COUNT, 0, 0, 1, 0, "LIST", lvt_files_algo },
};

static int lvt_files_button(uint32_t id, uint32_t down)
{
    if (lvt_list_button(&lvt_files.list, id, down))
        return 1;
    if (id == BTN_OCTDN && !down) {     /* nothing to go up to: the page closes */
        nav_open_view(VIEW_HOME);
        return 1;
    }
    return 0;
}

static const modd_page_t PAGE_FILES = {
    .name   = "FILES",
    .title  = "Files",
#ifdef CONFIG_HOME_PAGE_FILES
    .view   = VIEW_HOME,
    .flags  = PAGEF_HOME,
#else
    .view   = VIEW_DEMO,
    .flags  = PAGEF_SYSTEM,
#endif
    .enter  = lvt_files_enter,
    .leave  = lvt_files_leave,
    .status = lvt_files_status,
    .draw   = lvt_files_draw,
    .controls  = FILES_CONTROLS,
    .ncontrols = 2,
    .button = lvt_files_button,
    .help_text =
        "ALGO    Scroll list\n"
        "OCT+    Open / select\n"
        "OCT-    Back / close",
};
