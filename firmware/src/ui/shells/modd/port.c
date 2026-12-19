// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Dmitry Kireev (@DimmKirr)
/* Canvas display port for the FM-1: two strip buffers, lcd.c's DMA.
 *
 * Display: Melodee's ST7789 driver (ports/melodee/shell/lcd.c). lcd_blit() starts a DMA
 * transfer and returns; lcd_sync() waits for it. The canvas draws in strips (240 x 24
 * pixels) into two buffers, drawing the next strip while the last one is on the bus. */

#define LVT_W 240
#define LVT_H 240
#define LVT_BUF_ROWS 24u

static uint32_t lvt_tick(void) { return fm1_ms; }

static uint8_t cv_buf_idx;

static void lvt_port_init(void)
{
    cv_px = cv_buf[0];
    cv_buf_idx = 0;
}

static void cv_swap_buf(void)
{
    cv_buf_idx ^= 1u;
    cv_px = cv_buf[cv_buf_idx];
}
