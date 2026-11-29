// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Dmitry Kireev (@DimmKirr)

#if defined(CONFIG_LWIP) && defined(CONFIG_OTA_HTTP)

#ifndef CONFIG_MODD_REPOSITORY_URL
#define CONFIG_MODD_REPOSITORY_URL "https://modd-firmware.kirr.dev/"
#endif

#define OTA_MAX_RELEASES 5

enum {
    OTA_IDLE = 0,
    OTA_WAIT_DISK,
    OTA_FETCH_RELEASES,
    OTA_WAIT_RELEASES,
    OTA_SHOW_LIST,
    OTA_DOWNLOAD,
    OTA_WAIT_DOWNLOAD,
    OTA_DONE,
    OTA_ERROR
};

#define OTA_DISK_TIMEOUT_MS 10000

struct ota_release {
    char name[40];
    char version[24];
    char file[96];
    uint32_t size;
};

static struct {
    uint8_t state;
    struct ota_release releases[OTA_MAX_RELEASES];
    uint8_t n_releases;
    uint8_t selected;
    FIL     fil;
    uint8_t fil_open;
    uint32_t dl_total;
    char    dl_filename[32];
    char    repo_host[64];
    char    repo_path[96];
    uint16_t repo_port;
    uint8_t disk_need_held;
    uint32_t wait_start_ms;
} ota __attribute__((section(".pool_net")));

static uint32_t str_copy(char *dst, uint32_t pos, uint32_t max, const char *src)
{
    if (max == 0)
        return 0;
    while (*src && pos + 1 < max)
        dst[pos++] = *src++;
    dst[pos] = 0;
    return pos;
}

/* Parse CONFIG_MODD_REPOSITORY_URL into host, path, port, TLS flag.
   Accepts "http[s]://host[:port]/path" or just "host[:port]/path". */
static void ota_parse_url(void)
{
    const char *url = CONFIG_MODD_REPOSITORY_URL;
    const char *p = url;
    uint32_t i;
    uint8_t is_https = 0;

    /* skip scheme, detect https */
    if (p[0] == 'h' && p[1] == 't' && p[2] == 't' && p[3] == 'p') {
        p += 4;
        if (*p == 's') { is_https = 1; p++; }
        if (p[0] == ':' && p[1] == '/' && p[2] == '/') p += 3;
    }

    /* extract host (up to ':', '/' or end) */
    i = 0;
    while (*p && *p != ':' && *p != '/' && i + 1 < sizeof(ota.repo_host))
        ota.repo_host[i++] = *p++;
    ota.repo_host[i] = 0;

    /* port: default 443 for https, 80 for http */
    ota.repo_port = is_https ? 443 : 80;
    if (*p == ':') {
        uint16_t port = 0;
        p++;
        while (*p >= '0' && *p <= '9')
            port = port * 10 + (uint16_t)(*p++ - '0');
        if (port > 0)
            ota.repo_port = port;
    }

    /* path (everything from first '/' onward) */
    i = 0;
    if (*p == '/') {
        while (*p && i + 1 < sizeof(ota.repo_path))
            ota.repo_path[i++] = *p++;
    } else {
        ota.repo_path[i++] = '/';
    }
    /* ensure trailing slash */
    if (i > 0 && ota.repo_path[i - 1] != '/' && i + 1 < sizeof(ota.repo_path))
        ota.repo_path[i++] = '/';
    ota.repo_path[i] = 0;

    /* enable TLS for https or port 443 */
    http_set_tls(is_https || ota.repo_port == 443);
}

static int32_t ota_find(const uint8_t *buf, uint32_t from, uint32_t end, const char *needle)
{
    uint32_t nl = 0;
    uint32_t i;
    while (needle[nl])
        nl++;
    if (nl == 0 || end < nl)
        return -1;
    for (i = from; i + nl <= end; i++) {
        uint32_t k = 0;
        while (k < nl && buf[i + k] == (uint8_t)needle[k])
            k++;
        if (k == nl)
            return (int32_t)i;
    }
    return -1;
}

static uint32_t ota_atou(const char *s)
{
    uint32_t v = 0;
    while (*s >= '0' && *s <= '9')
        v = v * 10 + (uint32_t)(*s++ - '0');
    return v;
}

static uint32_t ota_strlen(const char *s)
{
    uint32_t n = 0;
    while (s[n])
        n++;
    return n;
}

/* Parse R2 index.json: { "builds": [ { "name", "version", "file", "size" }, ... ] } */
static void ota_parse_releases(const uint8_t *json, uint32_t len)
{
    char tmp[16];
    uint32_t pos = 0;

    ota.n_releases = 0;

    /* find the "builds" array */
    int32_t ba = ota_find(json, 0, len, "\"builds\"");
    if (ba < 0)
        return;
    pos = (uint32_t)ba + 8;

    /* iterate over objects: scan for "file" as the anchor for each build entry */
    while (ota.n_releases < OTA_MAX_RELEASES) {
        int32_t p = ota_find(json, pos, len, "\"file\"");
        if (p < 0)
            break;

        /* determine the extent of this object: scan backward for '{' isn't
           easy with mini_json, so use the region between successive "file" keys */
        int32_t q = ota_find(json, (uint32_t)p + 6, len, "\"file\"");
        uint32_t end = q < 0 ? len : (uint32_t)q;

        /* scan backward from "file" to find the start of this object (previous '}' or '[') */
        uint32_t obj_start = pos;
        {
            int32_t br = (int32_t)p - 1;
            while (br >= (int32_t)pos) {
                if (json[br] == '{') { obj_start = (uint32_t)br; break; }
                br--;
            }
        }
        uint32_t region_start = obj_start;
        uint32_t region_len = end - region_start;

        struct ota_release *r = &ota.releases[ota.n_releases];
        r->name[0] = 0;
        r->version[0] = 0;
        r->file[0] = 0;
        r->size = 0;

        mini_json_extract(json + region_start, region_len, "file", r->file, sizeof(r->file));
        if (!r->file[0]) {
            pos = end;
            continue;
        }

        /* only accept .fwsc / .fws files */
        {
            uint32_t fl = ota_strlen(r->file);
            int is_fw = 0;
            if (fl >= 5 && r->file[fl-5] == '.' && r->file[fl-4] == 'f' &&
                r->file[fl-3] == 'w' && r->file[fl-2] == 's' && r->file[fl-1] == 'c')
                is_fw = 1;
            if (!is_fw && fl >= 4 && r->file[fl-4] == '.' && r->file[fl-3] == 'f' &&
                r->file[fl-2] == 'w' && r->file[fl-1] == 's')
                is_fw = 1;
            if (!is_fw) {
                pos = end;
                continue;
            }
        }

        mini_json_extract(json + region_start, region_len, "name", r->name, sizeof(r->name));
        mini_json_extract(json + region_start, region_len, "version", r->version, sizeof(r->version));
        tmp[0] = 0;
        if (mini_json_extract(json + region_start, region_len, "size", tmp, sizeof(tmp)))
            r->size = ota_atou(tmp);

        ota.n_releases++;
        pos = end;
    }
}

static void ota_releases_cb(int status, const uint8_t *body, uint32_t body_len, void *ctx)
{
    (void)ctx;
    if (ota.state != OTA_FETCH_RELEASES && ota.state != OTA_WAIT_RELEASES)
        return;
    if (status != 200 || !body) {
        toast_error("Update check failed");
        ota.state = OTA_IDLE;
        return;
    }
    ota_parse_releases(body, body_len);
    modd_log_int("ota: releases=", (int32_t)ota.n_releases);
    if (ota.n_releases) {
        ota.selected = 0;
        ota.state = OTA_SHOW_LIST;
    } else {
        toast_status("No releases");
        ota.state = OTA_IDLE;
    }
}

static void ota_disk_release(void)
{
    if (ota.disk_need_held) {
        udisk_release();
        ota.disk_need_held = 0;
    }
}

static void ota_fetch_index(void)
{
    char index_path[128];
    uint32_t o;

    ota_parse_url();
    modd_log("ota: checking " CONFIG_MODD_REPOSITORY_URL);
    ota.n_releases = 0;
    ota.state = OTA_FETCH_RELEASES;

    o = str_copy(index_path, 0, sizeof(index_path), ota.repo_path);
    str_copy(index_path, o, sizeof(index_path), "index.json");

    http_set_port(ota.repo_port);
    if (http_get(ota.repo_host, index_path, ota_releases_cb, 0) != 0) {
        ota.state = OTA_IDLE;
        toast_error("Update check failed");
        return;
    }
    toast_status("Checking...");
}

static void ota_http_start(void)
{
    if (ota.state != OTA_IDLE && ota.state != OTA_DONE && ota.state != OTA_ERROR)
        return;
    if (!net_get_ip()) {
        modd_log("ota: no network");
        toast_error("No network");
        return;
    }
    if (http_busy()) {
        modd_log("ota: network busy");
        toast_error("Network busy");
        return;
    }

    /* acquire the USB disk if not already mounted */
    if (!udisk_mounted) {
        if (!ota.disk_need_held) {
            udisk_need();
            ota.disk_need_held = 1;
        }
        ota.state = OTA_WAIT_DISK;
        ota.wait_start_ms = fm1_ms;
        toast_status("Waiting for disk...");
        modd_log("ota: waiting for USB disk");
        return;
    }

    ota_fetch_index();
}

static void ota_download_cb(int status, const uint8_t *body, uint32_t body_len, void *ctx)
{
    (void)body;
    (void)ctx;
    if (ota.fil_open) {
        f_close(&ota.fil);
        ota.fil_open = 0;
    }
    if (ota.state != OTA_DOWNLOAD && ota.state != OTA_WAIT_DOWNLOAD) {
        return;
    }
    if (status == 200) {
        ota.dl_total = body_len;
        toast_status("SAVED - REBOOT TO FLASH");
        ota.state = OTA_DONE;
        modd_log("ota: download saved");
        modd_log_int("ota: bytes", (int32_t)body_len);
    } else {
        toast_error("Download failed");
        ota.state = OTA_ERROR;
    }
    ota_disk_release();
}

static void ota_select(uint8_t idx)
{
    char dl_path[192];
    uint32_t o;

    if (ota.state != OTA_SHOW_LIST || idx >= ota.n_releases)
        return;
    ota.selected = idx;

    str_copy(ota.dl_filename, 0, sizeof(ota.dl_filename), "UPDATE.FWS");

    FRESULT fr = f_open(&ota.fil, ota.dl_filename, FA_WRITE | FA_CREATE_ALWAYS);
    if (fr != FR_OK) {
        modd_log_int("ota: disk err=", (int32_t)fr);
        toast_error("Disk write error");
        ota.state = OTA_ERROR;
        return;
    }
    ota.fil_open = 1;
    ota.dl_total = ota.releases[idx].size;
    ota.state = OTA_DOWNLOAD;
    modd_log("ota: starting download");

    /* build download path: repo_path + file */
    o = str_copy(dl_path, 0, sizeof(dl_path), ota.repo_path);
    str_copy(dl_path, o, sizeof(dl_path), ota.releases[idx].file);

    http_set_port(ota.repo_port);
    if (http_download_to_file(ota.repo_host, dl_path,
                              &ota.fil, ota_download_cb, 0) != 0) {
        f_close(&ota.fil);
        ota.fil_open = 0;
        toast_error("Download failed");
        ota.state = OTA_ERROR;
        return;
    }
    toast_status("DOWNLOADING...");
}

static void ota_http_cancel(void)
{
    ota_disk_release();
    ota.state = OTA_IDLE;
}

static int ota_http_busy(void)
{
    return ota.state != OTA_IDLE && ota.state != OTA_DONE && ota.state != OTA_ERROR;
}

static uint8_t ota_http_n_releases(void)
{
    return ota.n_releases;
}

static void ota_http_poll(void)
{
    if (ota.state == OTA_WAIT_DISK) {
        if (udisk_mounted) {
            modd_log("ota: disk ready");
            ota_fetch_index();
        } else if (fm1_ms - ota.wait_start_ms > OTA_DISK_TIMEOUT_MS) {
            modd_log("ota: disk timeout");
            toast_error("No USB disk");
            if (ota.disk_need_held) {
                udisk_release();
                ota.disk_need_held = 0;
            }
            ota.state = OTA_IDLE;
        }
    }
}

static uint32_t ota_utoa(uint32_t v, char *buf, uint32_t pos, uint32_t max)
{
    char tmp[12];
    uint32_t n = 0, i;
    if (v == 0) { if (pos + 1 < max) buf[pos++] = '0'; buf[pos] = 0; return pos; }
    while (v) { tmp[n++] = (char)('0' + v % 10u); v /= 10u; }
    for (i = n; i > 0 && pos + 1 < max; i--) buf[pos++] = tmp[i - 1u];
    buf[pos] = 0;
    return pos;
}

static void ota_size_fmt(uint32_t bytes, char *buf, uint32_t max)
{
    uint32_t p = 0;
    if (bytes >= 1048576u) {
        p = ota_utoa(bytes / 1048576u, buf, p, max);
        if (p + 1 < max) buf[p++] = '.';
        p = ota_utoa((bytes % 1048576u) * 10u / 1048576u, buf, p, max);
        if (p + 1 < max) buf[p++] = 'M';
    } else if (bytes >= 1024u) {
        p = ota_utoa(bytes / 1024u, buf, p, max);
        if (p + 1 < max) buf[p++] = 'K';
    } else {
        p = ota_utoa(bytes, buf, p, max);
        if (p + 1 < max) buf[p++] = 'b';
    }
    buf[p] = 0;
}

static char ota_detail_buf[12];

static uint32_t ota_list_count(void) { return ota.n_releases; }
static void ota_list_entry(uint32_t i, modd_list_entry_t *e)
{
    if (i >= ota.n_releases) return;
    e->name = ota.releases[i].name[0] ? ota.releases[i].name : ota.releases[i].file;
    ota_size_fmt(ota.releases[i].size, ota_detail_buf, sizeof ota_detail_buf);
    e->detail = ota_detail_buf;
    e->kind = LIST_REMOTE;
}
static const char *ota_list_select(uint32_t i)
{
    ota_select((uint8_t)i);
    return ota.state == OTA_DOWNLOAD ? "DOWNLOADING..." : "ERROR";
}
static const char *ota_list_status(void)
{
    static char buf[32];
    if (ota.state == OTA_DOWNLOAD || ota.state == OTA_WAIT_DOWNLOAD) {
        uint32_t pct = 0, p;
        if (ota.dl_total > 0 && http_state.dl_written <= ota.dl_total)
            pct = http_state.dl_written * 100u / ota.dl_total;
        p = str_copy(buf, 0, sizeof buf, "DOWNLOADING ");
        p = ota_utoa(pct, buf, p, sizeof buf);
        str_copy(buf, p, sizeof buf, "%");
        return buf;
    }
    if (ota.state == OTA_DONE)
        return "SAVED - REBOOT TO FLASH";
    if (ota.state == OTA_ERROR)
        return "ERROR";
    return 0;
}
static int ota_list_poll(void)
{
    return ota.state == OTA_DOWNLOAD || ota.state == OTA_WAIT_DOWNLOAD;
}
static const modd_list_src_t LIST_OTA = {
    .count  = ota_list_count,
    .entry  = ota_list_entry,
    .actions = {
        [LIST_SHORT_PLUS] = { "+", "download", ota_list_select },
    },
    .status = ota_list_status,
    .poll   = ota_list_poll,
};

#else

static void ota_http_start(void) {}
static void ota_http_cancel(void) {}
static void ota_select(uint8_t idx) { (void)idx; }
static int  ota_http_busy(void) { return 0; }
static void ota_http_poll(void) {}
static uint8_t ota_http_n_releases(void) { return 0; }

#endif
