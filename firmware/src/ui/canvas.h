// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Dmitry Kireev (@DimmKirr)
/* canvas.h — strip-based canvas renderer for the modd shell.
 * Primitives match Felucca's cv_* API (gfx.c) so upstream UI pages
 * can render through the same contract with their own visual character. */

#ifndef MODD_CANVAS_H
#define MODD_CANVAS_H

#include <stdint.h>
#include <stdarg.h>
#include <string.h>

#define CV_W   240u
#define CV_H   240u
#define CV_STRIP_H 24u
#define CV_STRIP_PX (CV_W * CV_STRIP_H)
#define CV_BUF_H   28u                    /* max height for a single render pass (footer is 28) */
#define CV_BUF_PX  (CV_W * CV_BUF_H)

/* ------------------------------------------------------------- font --- */
typedef struct {
    uint8_t  w, h;       /* ink bounding box */
    int8_t   bx;         /* bearing x (pixels left of pen) */
    int8_t   by;         /* bearing y (baseline-to-top offset, positive = above draw origin) */
    uint16_t adv;        /* advance width in 1/16 px */
    uint16_t off;        /* byte offset into font data */
} cv_glyph_t;

typedef struct {
    uint8_t  line_h;     /* line height in px */
    uint8_t  asc;        /* ascent from top to baseline */
    uint8_t  first;      /* first ASCII code */
    uint8_t  last;       /* last ASCII code */
    uint8_t  nex;        /* extra glyphs beyond ASCII range */
    const cv_glyph_t *g; /* glyph table: [first..last] then [extras] */
    const uint8_t *data; /* 4-bit alpha bitmap data, 2 pixels per byte */
    const uint8_t *ex;   /* extra glyph codes */
} cv_font_t;

/* text alignment for cv_text_aligned */
#define CV_ALIGN_LEFT   0u
#define CV_ALIGN_CENTER 1u
#define CV_ALIGN_RIGHT  2u

#endif /* MODD_CANVAS_H */
