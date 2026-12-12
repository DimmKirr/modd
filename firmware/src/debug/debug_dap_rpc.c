// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Dmitry Kireev (@DimmKirr)
/* SysEx RPC commands (D_INFO, D_PAGE, D_INPUT, D_PARAM, D_TRACK, D_LCD).
 * Mirrors the REST API over USB-MIDI SysEx.
 *
 * Included AFTER api_ctl.c (needs nav_pages, api_page_goto, api_tap,
 * modd_pg_read, modd_sel, ENGINES, lcd_shadow, lv_refr_now).
 * debug_dap.c (included earlier) forward-declares dbg_rpc_dispatch()
 * and calls it from its default case. */

#ifdef CONFIG_DEBUG_DAP

static int dbg_rpc_dispatch(uint32_t cmd, uint32_t seq,
                            const uint8_t *dec, uint32_t len)
{
    switch (cmd) {

    case DBG_D_INFO: {
        static uint8_t ib[128];
        uint32_t n = 0;
        ib[n++] = DBG_D_OK;
        n = dbg_strcpy(ib, n, sizeof ib, CONFIG_FIRMWARE_VERSION);
        dbg_wr32(ib + n, fm1_ms);
        n += 4u;
        n = dbg_strcpy(ib, n, sizeof ib,
                        nav_npage ? nav_pages[nav_cur]->name : "");
#ifdef CONFIG_AUDIO
        {
            uint32_t s = modd_sel();
            uint32_t e = modd_engine_of(modd_trk(s));
            n = dbg_strcpy(ib, n, sizeof ib,
                           e < NENGINES && ENGINES[e]->name ? ENGINES[e]->name : "");
        }
#else
        n = dbg_strcpy(ib, n, sizeof ib, "");
#endif
        dbg_reply(cmd, seq, ib, n);
        return 1;
    }

    case DBG_D_PAGE: {
        static uint8_t pb[64];
        uint32_t n = 0;
        if (len >= 1u && dec[0] != 0) {
            char page[24];
            uint32_t i = 0, pn = 0, idx = 0;
            int rc;
            for (; dec[i] && i < len && pn < sizeof page - 1u; i++, pn++) {
                uint8_t ch = dec[i];
                page[pn] = (ch == '-' || ch == '_') ? ' ' : (char)ch;
            }
            page[pn] = 0;
            rc = api_page_goto(page, "", &idx);
            pb[n++] = (rc == API_GOTO_OK) ? DBG_D_OK : DBG_D_BAD;
            n = dbg_strcpy(pb, n, sizeof pb,
                           nav_npage ? nav_pages[nav_cur]->name : "");
        } else {
            pb[n++] = DBG_D_OK;
            n = dbg_strcpy(pb, n, sizeof pb,
                           nav_npage ? nav_pages[nav_cur]->name : "");
        }
        dbg_reply(cmd, seq, pb, n);
        return 1;
    }

#ifdef CONFIG_RPC_INPUT
    case DBG_D_INPUT: {
        uint8_t type = len >= 1u ? dec[0] : 0;
        uint8_t sub  = len >= 2u ? dec[1] : 0;
        uint8_t id   = len >= 3u ? dec[2] : 0;
        int16_t value = 0;
        uint8_t st = DBG_D_OK;
        if (len >= 5u)
            value = (int16_t)((uint16_t)dec[3] | ((uint16_t)dec[4] << 8));
        switch (type) {
        case 1:
            if (sub == 0) {
                if (!api_tap(1u, 1u << id, value > 0 ? (uint32_t)value : 80u))
                    st = 2;
            } else {
                api_hold(1u, 1u << id, sub == 1 ? 1 : 0);
            }
            break;
        case 2:
            fm1_enc_inject((uint32_t)id, (int32_t)value);
            break;
        case 3:
            if (sub == 0) {
                if (!api_tap(2u, (uint32_t)(uint16_t)value, 80u))
                    st = 2;
            } else {
                api_hold(2u, (uint32_t)(uint16_t)value, sub == 1 ? 1 : 0);
            }
            break;
#ifdef CONFIG_AUDIO
        case 4:
            if (sub == 1)
                master_pot_override = -1;
            else
                master_pot_override = (int32_t)(uint16_t)value;
            break;
#endif
        default:
            st = 1;
            break;
        }
        dbg_reply(cmd, seq, &st, 1);
        return 1;
    }
#else
    case DBG_D_INPUT: {
        uint8_t st = DBG_D_BAD;
        dbg_reply(cmd, seq, &st, 1);
        return 1;
    }
#endif /* CONFIG_RPC_INPUT */

    case DBG_D_PARAM: {
        static uint8_t xb[64];
        uint32_t n = 0;
        uint8_t idx = len >= 1u ? dec[0] : 0;
        uint8_t mode = len >= 2u ? dec[1] : 0;
        if (mode == 1 && len >= 4u) {
            int16_t val = (int16_t)((uint16_t)dec[2] | ((uint16_t)dec[3] << 8));
            if (modd_pg_set((uint32_t)idx, 0, val)) {
                xb[0] = DBG_D_BAD;
                dbg_reply(cmd, seq, xb, 1);
                return 1;
            }
        }
        {
            modd_card_t c[4];
            uint32_t nc = modd_pg_read((uint32_t)idx, c, 4);
            xb[n++] = DBG_D_OK;
            xb[n++] = idx;
            if (nc > 0) {
                xb[n++] = (uint8_t)(c[0].value & 0xFF);
                xb[n++] = (uint8_t)((c[0].value >> 8) & 0xFF);
                n = dbg_strcpy(xb, n, sizeof xb, c[0].label ? c[0].label : "");
            } else {
                xb[n++] = 0;
                xb[n++] = 0;
                n = dbg_strcpy(xb, n, sizeof xb, "");
            }
        }
        dbg_reply(cmd, seq, xb, n);
        return 1;
    }

#ifdef CONFIG_AUDIO
    case DBG_D_TRACK: {
        static uint8_t tb[64];
        uint32_t n = 0, s, e;
        s = modd_sel();
        e = modd_engine_of(modd_trk(s));
        tb[n++] = DBG_D_OK;
        tb[n++] = (uint8_t)s;
        tb[n++] = (uint8_t)e;
        tb[n++] = (uint8_t)modd_trk(s)->preset;
        n = dbg_strcpy(tb, n, sizeof tb,
                       e < NENGINES && ENGINES[e]->name ? ENGINES[e]->name : "");
        dbg_reply(cmd, seq, tb, n);
        return 1;
    }
#else
    case DBG_D_TRACK: {
        uint8_t st = DBG_D_BAD;
        dbg_reply(cmd, seq, &st, 1);
        return 1;
    }
#endif /* CONFIG_AUDIO */

#ifdef CONFIG_DEBUG_FRAMEBUFFER
    case DBG_D_LCD_META: {
        static uint8_t mb[12];
        uint32_t sz = LCDFB_W * LCDFB_H * 2u;
        mb[0] = DBG_D_OK;
        mb[1] = (uint8_t)(LCDFB_W);       mb[2] = (uint8_t)(LCDFB_W >> 8);
        mb[3] = (uint8_t)(LCDFB_H);       mb[4] = (uint8_t)(LCDFB_H >> 8);
        mb[5] = 0x01;
        dbg_wr32(mb + 6, sz);
        dbg_reply(cmd, seq, mb, 10);
        return 1;
    }
    case DBG_D_LCD: {
        static uint8_t lb[260];
        uint32_t off = len >= 4u ? dbg_rd32(dec) : 0;
        uint32_t total = LCDFB_W * LCDFB_H * 2u;
        uint32_t chunk, i;
        if (off == 0) {
            lv_obj_invalidate(lv_screen_active());
            lv_refr_now(NULL);
            lcdfb_frozen = 1;
        }
        if (off >= total) {
            lcdfb_frozen = 0;
            lb[0] = DBG_D_OK;
            dbg_reply(cmd, seq, lb, 1);
            return 1;
        }
        chunk = total - off;
        if (chunk > 256u) chunk = 256u;
        lb[0] = DBG_D_OK;
        for (i = 0; i < chunk; i++)
            lb[1 + i] = ((const uint8_t *)lcd_shadow)[off + i];
        if (off + chunk >= total)
            lcdfb_frozen = 0;
        dbg_reply(cmd, seq, lb, 1u + chunk);
        return 1;
    }
#elif defined(CONFIG_UI_SHELL_MODD)
    /* Strip-based screenshot: renders one 24-row LVGL strip at a time
     * into a small static buffer (~11.5 KB). No shadow framebuffer needed.
     * The host reads 256-byte chunks sequentially; when the offset crosses
     * a strip boundary we re-render that strip via flush-callback capture. */
    case DBG_D_LCD_META: {
        static uint8_t mb[12];
        uint32_t sz = LVT_W * LVT_H * 2u;
        mb[0] = DBG_D_OK;
        mb[1] = (uint8_t)(LVT_W);        mb[2] = (uint8_t)(LVT_W >> 8);
        mb[3] = (uint8_t)(LVT_H);        mb[4] = (uint8_t)(LVT_H >> 8);
        mb[5] = 0x01;
        dbg_wr32(mb + 6, sz);
        shot_cur_strip = -1;
        dbg_reply(cmd, seq, mb, 10);
        return 1;
    }
    case DBG_D_LCD: {
        static uint8_t lb[260];
        uint32_t off = len >= 4u ? dbg_rd32(dec) : 0;
        uint32_t total = LVT_W * LVT_H * 2u;
        uint32_t strip, strip_off, chunk, i;
        if (off >= total) {
            shot_cur_strip = -1;
            lb[0] = DBG_D_OK;
            dbg_reply(cmd, seq, lb, 1);
            return 1;
        }
        strip = off / SHOT_STRIP_BYTES;
        if ((int32_t)strip != shot_cur_strip)
            shot_render_strip(strip);
        strip_off = off - strip * SHOT_STRIP_BYTES;
        chunk = SHOT_STRIP_BYTES - strip_off;
        if (chunk > total - off)
            chunk = total - off;
        if (chunk > 256u) chunk = 256u;
        lb[0] = DBG_D_OK;
        for (i = 0; i < chunk; i++)
            lb[1 + i] = shot_buf[strip_off + i];
        dbg_reply(cmd, seq, lb, 1u + chunk);
        return 1;
    }
#endif

    default:
        return 0;
    }
}

#endif /* CONFIG_DEBUG_DAP */
