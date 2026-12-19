// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Dmitry Kireev (@DimmKirr)
/* DISK: the USB disk's state and volume, one row per field, the disk's state in the
 * footer (OFF, FAT32, ERR, WAIT, SCAN, ---). SELECT goes on to FILES.
 *
 *   mounted   Status, Type, Capacity, Volume, Files, Device (VID:PID), Cluster
 *   not       Status (Off, Error, Enumerating, Scanning, Not mounted), then where to turn
 *             the disk on, or the attached device's VID and PID
 *
 * The page needs the disk while it is open (udisk_need / udisk_release). Values are re-read when the disk's state changes and once a second. */

#define LVT_DISK_ROWS 7u

static struct {
    const char *key[LVT_DISK_ROWS];
    char        val[LVT_DISK_ROWS][24];
    uint32_t    nrows, shown_ms, state;
} lvt_disk;

static void lvt_disk_set(uint32_t i, const char *key, const char *fmt, ...)
{
    va_list ap;
    if (i >= LVT_DISK_ROWS) return;
    lvt_disk.key[i] = key;
    va_start(ap, fmt);
    cv_vsnprintf(lvt_disk.val[i], sizeof lvt_disk.val[i], fmt, ap);
    va_end(ap);
}

/* sectors of 512 bytes as "512 MB" or "14.9 GB" */
static void lvt_disk_size(uint32_t i, const char *key, uint32_t sectors)
{
    uint32_t mb = sectors / 2048u;
    if (mb >= 1024u)
        lvt_disk_set(i, key, "%u.%u GB", (unsigned)(mb / 1024u), (unsigned)((mb % 1024u) * 10u / 1024u));
    else
        lvt_disk_set(i, key, "%u MB", (unsigned)mb);
}

static uint32_t lvt_disk_state(void)
{
    return (uint32_t)udisk_is_enabled() | (uint32_t)(udisk_is_mounted() ? 2u : 0u) |
           (uint32_t)(udisk_active ? 4u : 0u) | ((uint32_t)uhost.state << 8);
}

static void lvt_disk_show(void)
{
    uint32_t n = 0;
    if (!udisk_is_mounted()) {
        const char *st = "Not mounted";
        if (!udisk_is_enabled())                 st = "Off";
        else if (uhost.state == UHOST_ERROR)     st = "Error";
        else if (uhost.state == UHOST_ATTACHED)  st = "Enumerating";
        else if (udisk_active)                   st = "Scanning";
        lvt_disk_set(n++, "Status", "%s", st);
        if (!udisk_is_enabled()) {               /* the DISK setting is off: say where it is */
            lvt_disk_set(n++, "Turn on", "Settings HW");
        } else if (uhost.vid) {
            lvt_disk_set(n++, "VID", "0x%04X", (unsigned)uhost.vid);
            lvt_disk_set(n++, "PID", "0x%04X", (unsigned)uhost.pid);
        }
    } else {
        const char *fs = udisk_fs.fs_type == FS_FAT32 ? "FAT32" : udisk_fs.fs_type == FS_FAT16 ? "FAT16"
                       : udisk_fs.fs_type == FS_FAT12 ? "FAT12" : "FAT??";
        lvt_disk_set(n++, "Status", "Mounted");
        lvt_disk_set(n++, "Type", "%s", fs);
        lvt_disk_size(n++, "Capacity", uhost.capacity);
        lvt_disk_size(n++, "Volume", (udisk_fs.n_fatent - 2u) * (uint32_t)udisk_fs.csize);
        lvt_disk_set(n++, "Files", "%u", (unsigned)udisk_nentry);
        lvt_disk_set(n++, "Device", "0x%04X:0x%04X", (unsigned)uhost.vid, (unsigned)uhost.pid);
        lvt_disk_set(n++, "Cluster", "%u sec", (unsigned)udisk_fs.csize);
    }
    lvt_disk.nrows = n < LVT_DISK_ROWS ? n : LVT_DISK_ROWS;
    lvt_disk.shown_ms = fm1_ms;
    lvt_disk.state = lvt_disk_state();
    {
        const char *mid = "---";
        if (!udisk_is_enabled()) mid = "OFF";
        else if (udisk_is_mounted()) mid = "FAT32";
        else if (uhost.state == UHOST_ERROR) mid = "ERR";
        else if (uhost.state == UHOST_ATTACHED) mid = "WAIT";
        else if (udisk_active) mid = "SCAN";
        lvt_footer("", mid, "");
    }
}

static void lvt_disk_strip(int32_t y0)
{
    int32_t y = (int32_t)LVT_BODY_Y - y0;
    uint32_t i;
    lvt_caption_draw(8, y + 4, "DISK INFO");
    lvt_rule_draw(y + 20);
    for (i = 0; i < lvt_disk.nrows; i++) {
        int32_t ry = y + 26 + (int32_t)i * 20;
        lvt_caption_draw(8, ry + 2, lvt_disk.key[i]);
        cv_text_aligned(0, ry, (int32_t)CV_W - 8, &cv_font_14, lvt_pal.text, lvt_pal.bg,
                        lvt_disk.val[i], CV_ALIGN_RIGHT);
    }
}

static void lvt_disk_draw(void)
{
    uint32_t y;
    for (y = LVT_BODY_Y; y < LVT_FOOT_Y; y += CV_STRIP_H) {
        cv_begin(CV_W, CV_STRIP_H, lvt_pal.bg);
        lvt_disk_strip((int32_t)y);
        cv_blit(0, y);
        cv_swap_buf();
    }
}

static void lvt_disk_enter(void)
{
    udisk_need();
    lvt_disk_show();
}

static void lvt_disk_leave(void)
{
    udisk_release();
}

static void lvt_disk_status(void)
{
    if (lvt_disk_state() != lvt_disk.state || fm1_ms - lvt_disk.shown_ms >= 1000u)
        lvt_disk_show();
}

static const modd_page_t PAGE_DISK = {
    .name   = "DISK",
    .title  = "Disk",
    .view   = VIEW_DEMO,
    .flags  = PAGEF_SYSTEM,
    .enter  = lvt_disk_enter,
    .leave  = lvt_disk_leave,
    .status = lvt_disk_status,
    .draw   = lvt_disk_draw,
};
