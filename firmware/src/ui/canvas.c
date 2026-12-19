// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Dmitry Kireev (@DimmKirr)
/* canvas.c — strip-based canvas renderer.
 * Derived from Felucca's gfx.c (Copyright Leo Kuroshita / Hügelton Instruments,
 * GPL-3.0-only). Primitives match Felucca's cv_* API so upstream UI pages
 * can render through the same contract. */

#include "canvas.h"

/* ----------------------------------------------------------- buffers --- */
static uint16_t cv_buf[2][CV_BUF_PX] __attribute__((section(".pool"), aligned(4)));
static uint16_t *cv_px;
static uint32_t cv_w, cv_h;
static uint16_t cv_bg;
static int16_t cv_cy0, cv_cy1;

static inline uint16_t cv_swap16(uint32_t c)
{
    return (uint16_t)(((c >> 8) & 0xFFu) | ((c & 0xFFu) << 8));
}

#define CV_RGB(r, g, b) ((uint16_t)((((r) >> 3) << 11) | (((g) >> 2) << 5) | ((b) >> 3)))

/* ------------------------------------------------------------- core --- */
static void cv_begin(uint32_t w, uint32_t h, uint16_t bg)
{
    uint32_t i, n;
    uint16_t s = cv_swap16(bg);
    lcd_sync();
    cv_w = w;
    cv_h = h;
    cv_cy0 = 0;
    cv_cy1 = (int16_t)h;
    cv_bg = bg;
    n = w * h;
    for (i = 0; i < n; i++)
        cv_px[i] = s;
}

static void cv_blit(uint32_t x, uint32_t y)
{
    lcd_blit(x, y, cv_w, cv_h, cv_px);
}

static inline void cv_pset(int32_t x, int32_t y, uint16_t c)
{
    if ((uint32_t)x < cv_w && (uint32_t)y < cv_h)
        cv_px[(uint32_t)y * cv_w + (uint32_t)x] = cv_swap16(c);
}

/* -------------------------------------------------------- rectangles --- */
static void cv_rect(int32_t x, int32_t y, int32_t w, int32_t h, uint16_t c)
{
    int32_t x1 = x + w, y1 = y + h, i;
    uint16_t sc = cv_swap16(c);
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    if (x1 > (int32_t)cv_w) x1 = (int32_t)cv_w;
    if (y1 > (int32_t)cv_h) y1 = (int32_t)cv_h;
    for (; y < y1; y++)
        for (i = x; i < x1; i++)
            cv_px[(uint32_t)y * cv_w + (uint32_t)i] = sc;
}

static void cv_frame(int32_t x, int32_t y, int32_t w, int32_t h, uint16_t c)
{
    cv_rect(x, y, w, 1, c);
    cv_rect(x, y + h - 1, w, 1, c);
    cv_rect(x, y, 1, h, c);
    cv_rect(x + w - 1, y, 1, h, c);
}

/* -------------------------------------------------------------- line --- */
static void cv_line(int32_t x0, int32_t y0, int32_t x1, int32_t y1, uint16_t c)
{
    int32_t dx = x1 > x0 ? x1 - x0 : x0 - x1, sx = x0 < x1 ? 1 : -1;
    int32_t dy = y1 > y0 ? y0 - y1 : y1 - y0, sy = y0 < y1 ? 1 : -1;
    int32_t err = dx + dy, guard = 2000;
    while (guard--) {
        int32_t e2 = 2 * err;
        cv_pset(x0, y0, c);
        if (x0 == x1 && y0 == y1) break;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

static void cv_line_t(int32_t x0, int32_t y0, int32_t x1, int32_t y1, uint16_t c, int32_t thick)
{
    int32_t t;
    for (t = 0; t < thick; t++)
        cv_line(x0, y0 + t, x1, y1 + t, c);
}

/* ------------------------------------------------------- rounded rect --- */
static uint16_t cv_mix(uint16_t a, uint16_t b, int32_t pct)
{
    static const uint8_t SH[3] = {11, 5, 0}, MK[3] = {31, 63, 31};
    uint32_t out = 0, k;
    for (k = 0; k < 3u; k++) {
        int32_t x = (a >> SH[k]) & MK[k], d = (((b >> SH[k]) & MK[k]) - x) * pct;
        out |= (uint32_t)(x + (d + (d >= 0 ? 50 : -50)) / 100) << SH[k];
    }
    return (uint16_t)out;
}

static uint32_t cv_rr_cov(int32_t r, int32_t i, int32_t j)
{
    int32_t sx, sy, n = 0;
    for (sy = 0; sy < 4; sy++)
        for (sx = 0; sx < 4; sx++) {
            int32_t dx = r * 8 - ((i * 4 + sx) * 2 + 1);
            int32_t dy = r * 8 - ((j * 4 + sy) * 2 + 1);
            n += dx * dx + dy * dy <= r * r * 64;
        }
    return (uint32_t)n;
}

static void cv_rrect(int32_t x, int32_t y, int32_t w, int32_t h, int32_t r, uint16_t c, uint16_t under)
{
    int32_t i, j;
    if (r > w / 2) r = w / 2;
    if (r > h / 2) r = h / 2;
    if (r < 1) { cv_rect(x, y, w, h, c); return; }
    cv_rect(x + r, y, w - 2 * r, h, c);
    cv_rect(x, y + r, r, h - 2 * r, c);
    cv_rect(x + w - r, y + r, r, h - 2 * r, c);
    for (j = 0; j < r; j++)
        for (i = 0; i < r; i++) {
            uint32_t a = cv_rr_cov(r, i, j);
            uint16_t px = a >= 16u ? c : a == 0u ? under : cv_mix(under, c, (int32_t)(a * 100u / 16u));
            cv_pset(x + i, y + j, px);
            cv_pset(x + w - 1 - i, y + j, px);
            cv_pset(x + i, y + h - 1 - j, px);
            cv_pset(x + w - 1 - i, y + h - 1 - j, px);
        }
}

/* ----------------------------------------------- 4-bit alpha blit --- */
static const uint8_t CV_CURVE[16] = {0, 18, 36, 52, 69, 86, 102, 119, 136, 153, 170, 187, 204, 221, 238, 255};
#define CV_NRAMP 6u
static struct {
    uint16_t fg[CV_NRAMP], bg[CV_NRAMP], v[CV_NRAMP][16];
    uint32_t gen;
    uint8_t next, n;
} cv_rc;
static uint32_t cv_pal_gen;

static const uint16_t *cv_ramp(uint16_t fg, uint16_t bg)
{
    uint32_t i, a, k;
    uint16_t *v;
    static const uint8_t SH[3] = {11, 5, 0}, MK[3] = {31, 63, 31};
    if (cv_rc.gen != cv_pal_gen) {
        cv_rc.gen = cv_pal_gen;
        cv_rc.n = cv_rc.next = 0;
    }
    for (i = 0; i < cv_rc.n; i++)
        if (cv_rc.fg[i] == fg && cv_rc.bg[i] == bg)
            return cv_rc.v[i];
    i = cv_rc.next;
    cv_rc.next = (uint8_t)((i + 1u) % CV_NRAMP);
    if (cv_rc.n < CV_NRAMP) cv_rc.n++;
    cv_rc.fg[i] = fg;
    cv_rc.bg[i] = bg;
    v = cv_rc.v[i];
    for (a = 0; a < 16u; a++) {
        uint32_t out = 0;
        int32_t w = CV_CURVE[a];
        for (k = 0; k < 3u; k++) {
            int32_t x = (bg >> SH[k]) & MK[k], y = (fg >> SH[k]) & MK[k];
            out |= (uint32_t)(x + (((y - x) * w + 128) >> 8)) << SH[k];
        }
        v[a] = cv_swap16(out);
    }
    return v;
}

static void cv_alpha(int32_t x, int32_t y, uint32_t w, uint32_t h, const uint8_t *d, const uint16_t *rv)
{
    uint32_t k = 0, gx, gy;
    for (gy = 0; gy < h; gy++) {
        int32_t py = y + (int32_t)gy;
        uint16_t *row;
        if (py < cv_cy0 || py >= cv_cy1) { k += w; continue; }
        row = cv_px + (uint32_t)py * cv_w;
        for (gx = 0; gx < w; gx++, k++) {
            uint32_t v = (d[k >> 1] >> ((k & 1u) ? 0 : 4)) & 15u;
            int32_t px = x + (int32_t)gx;
            if (v && (uint32_t)px < cv_w)
                row[px] = rv[v];
        }
    }
}

/* ------------------------------------------------------------ text --- */
static int32_t cv_glyph_idx(const cv_font_t *f, uint32_t ch)
{
    if (ch >= f->first && ch <= f->last)
        return (int32_t)(ch - f->first);
    for (uint32_t i = 0; i < f->nex; i++)
        if (f->ex && f->ex[i] == ch)
            return (int32_t)(f->last - f->first + 1u + i);
    return -1;
}

static const cv_glyph_t *cv_glyph(const cv_font_t *f, uint32_t ch)
{
    int32_t k = cv_glyph_idx(f, ch);
    if (k < 0) k = cv_glyph_idx(f, '?');
    if (k < 0) k = 0;
    return &f->g[k];
}

static int32_t cv_text_width(const cv_font_t *f, const char *s)
{
    int32_t pen = 0;
    for (; *s; s++) {
        const cv_glyph_t *g = cv_glyph(f, (uint8_t)*s);
        pen += g->adv;
    }
    return (pen + 8) >> 4;
}

static int32_t cv_text_draw(int32_t x, int32_t y, const cv_font_t *f, uint16_t fg, uint16_t bg, const char *s)
{
    const uint16_t *rv = cv_ramp(fg, bg);
    int32_t pen = x << 4;
    for (; *s; s++) {
        const cv_glyph_t *g = cv_glyph(f, (uint8_t)*s);
        int32_t gx = ((pen + 8) >> 4) + g->bx;
        int32_t gy = y - (int32_t)g->by;
        if (g->w && g->h)
            cv_alpha(gx, gy, g->w, g->h, f->data + g->off, rv);
        pen += g->adv;
    }
    return (pen + 8) >> 4;
}

static void cv_text_aligned(int32_t x, int32_t y, int32_t w, const cv_font_t *f,
                            uint16_t fg, uint16_t bg, const char *s, uint32_t align)
{
    int32_t tw = cv_text_width(f, s);
    int32_t ox = x;
    if (align == CV_ALIGN_CENTER)
        ox = x + (w - tw) / 2;
    else if (align == CV_ALIGN_RIGHT)
        ox = x + w - tw;
    cv_text_draw(ox, y, f, fg, bg, s);
}

/* ----------------------------------------------- string helpers (no libc) --- */
static char *cv_strncpy(char *d, const char *s, uint32_t n)
{
    uint32_t i;
    for (i = 0; i < n && s[i]; i++) d[i] = s[i];
    for (; i < n; i++) d[i] = 0;
    return d;
}

static char *cv_strcpy(char *d, const char *s)
{
    char *r = d;
    while ((*d++ = *s++)) {}
    return r;
}

/* --------------------------------------------------- snprintf helper --- */
static int cv_vsnprintf(char *buf, uint32_t n, const char *fmt, va_list ap)
{
    uint32_t wi = 0;
    while (*fmt && wi < n - 1) {
        if (*fmt != '%') { buf[wi++] = *fmt++; continue; }
        fmt++;
        if (*fmt == '%') { buf[wi++] = '%'; fmt++; continue; }
        int plus = 0;
        uint32_t zpad = 0;
        if (*fmt == '+') { plus = 1; fmt++; }
        if (*fmt == '0') { fmt++; zpad = (uint32_t)(*fmt++ - '0'); }
        if (*fmt == 'd') {
            int32_t v = va_arg(ap, int32_t);
            char tmp[12]; uint32_t ti = 0;
            int neg = v < 0;
            uint32_t u = neg ? (uint32_t)(-(v + 1)) + 1u : (uint32_t)v;
            do { tmp[ti++] = '0' + (char)(u % 10); u /= 10; } while (u);
            while (ti < zpad) tmp[ti++] = '0';
            if (neg) tmp[ti++] = '-';
            else if (plus && v > 0) tmp[ti++] = '+';
            while (ti && wi < n - 1) buf[wi++] = tmp[--ti];
            fmt++;
        } else if (*fmt == 'u') {
            uint32_t v = va_arg(ap, uint32_t);
            char tmp[12]; uint32_t ti = 0;
            do { tmp[ti++] = '0' + (char)(v % 10); v /= 10; } while (v);
            while (ti < zpad) tmp[ti++] = '0';
            while (ti && wi < n - 1) buf[wi++] = tmp[--ti];
            fmt++;
        } else if (*fmt == 's') {
            const char *s = va_arg(ap, const char *);
            if (!s) s = "(null)";
            while (*s && wi < n - 1) buf[wi++] = *s++;
            fmt++;
        } else if (*fmt == 'c') {
            buf[wi++] = (char)va_arg(ap, int);
            fmt++;
        } else {
            buf[wi++] = '%';
            if (wi < n - 1) buf[wi++] = *fmt;
            fmt++;
        }
    }
    if (n > 0) buf[wi] = 0;
    return (int)wi;
}

static int cv_snprintf(char *buf, uint32_t n, const char *fmt, ...)
{
    va_list ap;
    int r;
    va_start(ap, fmt);
    r = cv_vsnprintf(buf, n, fmt, ap);
    va_end(ap);
    return r;
}

/* -------------------------------------------------- screenshot helper --- */
static void cv_render_strip(uint32_t y0, uint32_t h, uint16_t *out);
