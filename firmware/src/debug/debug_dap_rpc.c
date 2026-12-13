// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Dmitry Kireev (@DimmKirr)
/* SysEx RPC commands: mirrors the REST API over USB-MIDI SysEx.
 * D_INFO, D_PAGE, D_INPUT, D_PARAM, D_TRACK, D_LCD, D_PAGES,
 * D_TRACK_EXT, D_FX, D_LED, D_PAGE_SET, D_PARAM_TURN, D_LOG_TEXT,
 * D_LLM, D_LLM_GEN.
 *
 * Included AFTER api_ctl.c (needs nav_pages, api_page_goto, api_tap,
 * modd_pg_read, modd_sel, ENGINES, lcd_shadow, lv_refr_now).
 * debug_dap.c (included earlier) forward-declares dbg_rpc_dispatch()
 * and calls it from its default case. */

#ifdef CONFIG_DEBUG_DAP

/* D_PAGE stores the target here so D_PAGE_DATA reads the navigated page,
 * not nav_cur (which is deferred by UI_NAV_DEFERRED). */
static uint32_t dbg_page_target = UINT32_MAX;

static int dbg_rpc_dispatch(uint32_t cmd, uint32_t seq,
                            const uint8_t *dec, uint32_t len)
{
    switch (cmd) {

    case DBG_D_INFO: {
        static uint8_t ib[220];
        uint32_t n = 0;
        ib[n++] = DBG_D_OK;
        n = dbg_strcpy(ib, n, sizeof ib, "modd");
        n = dbg_strcpy(ib, n, sizeof ib, CONFIG_FIRMWARE_VERSION);
        dbg_wr32(ib + n, fm1_ms);               n += 4u;
        dbg_wr32(ib + n, fw_meta.build_time);   n += 4u;
        n = dbg_strcpy(ib, n, sizeof ib, fw_meta.git_sha);
        dbg_wr32(ib + n, net_get_ip());          n += 4u;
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
        /* init_* from boot info region */
        {
            volatile uint32_t *ir = (volatile uint32_t *)0x01C7C000u;
            dbg_wr32(ib + n, ir[1]); n += 4u;   /* init_info */
            dbg_wr32(ib + n, ir[3]); n += 4u;   /* init_detail */
            dbg_wr32(ib + n, ir[4]); n += 4u;   /* init_dn */
            dbg_wr32(ib + n, ir[5]); n += 4u;   /* init_up */
            dbg_wr32(ib + n, ir[6]); n += 4u;   /* init_idle */
        }
        /* diag_* (conditional on magic) */
        {
            volatile uint32_t *diag = (volatile uint32_t *)0x01C7FDE0u;
            if (diag[0] == 0xDEAD0001u && n + 25u <= sizeof ib) {
                ib[n++] = 1;
                dbg_wr32(ib + n, diag[1]); n += 4u;   /* diag_ld */
                dbg_wr32(ib + n, diag[2]); n += 4u;   /* diag_detail */
                dbg_wr32(ib + n, diag[3]); n += 4u;   /* diag_decision */
                dbg_wr32(ib + n, diag[4]); n += 4u;   /* diag_dn */
                dbg_wr32(ib + n, diag[5]); n += 4u;   /* diag_up */
                dbg_wr32(ib + n, diag[6]); n += 4u;   /* diag_idle */
            } else {
                ib[n++] = 0;
            }
        }
#ifdef CONFIG_OTA
        dbg_wr32(ib + n, ota_staged()); n += 4u;
#else
        dbg_wr32(ib + n, 0); n += 4u;
#endif
        /* crash record */
        if (fm1_crash.magic == FM1_CRASH_MAGIC && n + 33u <= sizeof ib) {
            ib[n++] = 1;
            dbg_wr32(ib + n, fm1_crash.pc);        n += 4u;
            dbg_wr32(ib + n, fm1_crash.rets);      n += 4u;
            dbg_wr32(ib + n, fm1_crash.sp);        n += 4u;
            dbg_wr32(ib + n, fm1_crash.vec);       n += 4u;
            dbg_wr32(ib + n, fm1_crash.dbg);       n += 4u;
            dbg_wr32(ib + n, fm1_crash.uptime_ms); n += 4u;
            dbg_wr32(ib + n, fm1_crash.count);     n += 4u;
            dbg_wr32(ib + n, fm1_crash.emu);       n += 4u;
        } else {
            ib[n++] = 0;
        }
        dbg_reply(cmd, seq, ib, n);
        return 1;
    }

    case DBG_D_PAGE: {
        static uint8_t pb[64];
        uint32_t n = 0, pidx;
        if (len >= 1u && dec[0] != 0) {
#ifdef CONFIG_RPC
            char page[24], sub[24];
            uint32_t i = 0, pn = 0, sn = 0, idx = 0;
            int rc;
            for (; i < len && dec[i] && pn < sizeof page - 1u; i++, pn++) {
                uint8_t ch = dec[i];
                page[pn] = (ch == '-' || ch == '_') ? ' ' : (char)ch;
            }
            page[pn] = 0;
            if (i < len && dec[i] == 0) i++;
            for (; i < len && dec[i] && sn < sizeof sub - 1u; i++, sn++)
                sub[sn] = (char)dec[i];
            sub[sn] = 0;
            rc = api_page_goto(page, sub, &idx);
            pb[n++] = (rc == API_GOTO_OK) ? DBG_D_OK : DBG_D_BAD;
            pidx = (rc == API_GOTO_OK) ? idx : nav_cur;
            n = dbg_strcpy(pb, n, sizeof pb,
                           pidx < nav_npage ? nav_pages[pidx]->name : "");
#else
            pb[n++] = DBG_D_BAD;
            pidx = nav_cur;
            n = dbg_strcpy(pb, n, sizeof pb,
                           nav_npage ? nav_pages[pidx]->name : "");
#endif
        } else {
            pb[n++] = DBG_D_OK;
            pidx = nav_cur;
            n = dbg_strcpy(pb, n, sizeof pb,
                           nav_npage ? nav_pages[pidx]->name : "");
        }
        pb[n++] = nav_npage ? (uint8_t)pidx : 0;
        pb[n++] = nav_modal ? 1u : 0u;
        dbg_page_target = pidx;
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
#elif defined(CONFIG_UI_SHELL_MODD) && defined(CONFIG_RPC)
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

    case DBG_D_PAGES: {
        static uint8_t pagesb[257];
        uint32_t n = 0, i, from = len >= 1u ? dec[0] : 0;
        pagesb[n++] = DBG_D_OK;
        pagesb[n++] = (uint8_t)nav_cur;
        pagesb[n++] = (uint8_t)nav_npage;
        pagesb[n++] = (uint8_t)from;
        for (i = from; i < nav_npage && n < sizeof pagesb - 20u; i++) {
            n = dbg_strcpy(pagesb, n, sizeof pagesb, nav_pages[i]->name);
            n = dbg_strcpy(pagesb, n, sizeof pagesb, nav_pages[i]->title);
            if (n < sizeof pagesb)
                pagesb[n++] = nav_pages[i]->view;
        }
        pagesb[3] = (uint8_t)i;
        dbg_reply(cmd, seq, pagesb, n);
        return 1;
    }

#ifdef CONFIG_AUDIO
    case DBG_D_TRACK_EXT: {
        static uint8_t tb[64];
        uint32_t n = 0, k, e;
        k = len >= 1u ? dec[0] : modd_sel();
        if (k > 3u) k = modd_sel();
        if (len >= 2u && dec[1] == 1 && len >= 3u) {
            modd_engine_select(modd_trk(k), (uint32_t)dec[2]);
            nav_dirty = 1;
        }
        e = modd_engine_of(modd_trk(k));
        tb[n++] = DBG_D_OK;
        tb[n++] = (uint8_t)k;
        tb[n++] = (uint8_t)e;
        tb[n++] = (uint8_t)modd_trk(k)->preset;
        tb[n++] = (uint8_t)(k == modd_sel() ? 1 : 0);
        n = dbg_strcpy(tb, n, sizeof tb,
                       e < NENGINES && ENGINES[e]->name ? ENGINES[e]->name : "");
        dbg_reply(cmd, seq, tb, n);
        return 1;
    }
#endif

#ifdef CONFIG_FX_HOST
    case DBG_D_FX: {
        static uint8_t fb[32];
        uint32_t n = 0;
        uint8_t subcmd = len >= 1u ? dec[0] : 0;
        if (subcmd == 1) {
            fx_req_off = 1;
        } else if (subcmd == 2 && len >= 3u) {
            fx_req_unit = 0;
            fx_req_type = (uint32_t)dec[1];
            fx_req_amount = (int32_t)dec[2];
            fx_req_on = 1;
        } else if (subcmd == 3 && len >= 4u) {
            fx_req_unit = (uint32_t)dec[1];
            fx_req_type = (uint32_t)dec[2];
            fx_req_amount = (int32_t)dec[3];
            fx_req_on = 1;
        }
        fb[n++] = DBG_D_OK;
        fb[n++] = (uint8_t)(fx_state_v & 3u);
        fb[n++] = (uint8_t)fx_slot_type;
        fb[n++] = (uint8_t)fx_slot_amount;
        dbg_wr32(fb + n, fx_slot_bytes); n += 4;
        n = dbg_strcpy(fb, n, sizeof fb,
                       fx_slot_unit ? fx_slot_unit->name : "");
        dbg_reply(cmd, seq, fb, n);
        return 1;
    }
#endif

    case DBG_D_LED: {
        uint8_t st = DBG_D_OK;
        uint8_t subcmd = len >= 1u ? dec[0] : 0;
        int32_t id = len >= 2u ? (int32_t)dec[1] : -1;
        uint32_t col, row;
        if (subcmd == 0) {
            api_led_override = (id >= 0);
            for (col = 0; col < FM1_NCOL; col++) {
                fm1_led[col] = 0;
                fm1_led_dim[0][col] = 0;
                fm1_led_dim[1][col] = 0;
                fm1_led_dim[2][col] = 0;
            }
            if (id >= 0) {
                for (col = 0; col < FM1_NCOL; col++)
                    for (row = 1; row < 5u; row++)
                        if (FM1_KEYMAP[row][col] == (int8_t)id)
                            fm1_led[col] |= (uint8_t)(1u << row);
            }
        } else if (subcmd == 1) {
            int32_t to = id;
            api_led_override = (to >= 14);
            for (col = 0; col < FM1_NCOL; col++) {
                fm1_led[col] = 0;
                fm1_led_dim[0][col] = 0;
                fm1_led_dim[1][col] = 0;
                fm1_led_dim[2][col] = 0;
            }
            if (to >= (int32_t)FM1_NOTE_KEY_FIRST) {
                uint32_t lid;
                for (lid = FM1_NOTE_KEY_FIRST; lid <= (uint32_t)to; lid++)
                    for (col = 0; col < FM1_NCOL; col++)
                        for (row = 1; row < 5u; row++)
                            if (FM1_KEYMAP[row][col] == (int8_t)lid)
                                fm1_led[col] |= (uint8_t)(1u << row);
            }
        } else {
            st = DBG_D_BAD;
        }
        dbg_reply(cmd, seq, &st, 1);
        return 1;
    }

    case DBG_D_PAGE_SET: {
        static uint8_t psb[8];
        uint32_t n = 0;
        if (len >= 3u) {
            uint8_t slot = dec[0];
            int16_t value = (int16_t)((uint16_t)dec[1] | ((uint16_t)dec[2] << 8));
            if (modd_fx_page_set((uint32_t)slot, (int32_t)value)) {
                psb[0] = DBG_D_BAD;
                dbg_reply(cmd, seq, psb, 1);
            } else {
                psb[n++] = DBG_D_OK;
                psb[n++] = slot;
                psb[n++] = (uint8_t)(value & 0xFF);
                psb[n++] = (uint8_t)((value >> 8) & 0xFF);
                dbg_reply(cmd, seq, psb, n);
            }
        } else {
            psb[0] = DBG_D_BAD;
            dbg_reply(cmd, seq, psb, 1);
        }
        return 1;
    }

    case DBG_D_PARAM_TURN: {
        static uint8_t ptb[16];
        uint32_t n = 0;
        if (len >= 4u) {
            uint8_t idx = dec[0];
            uint8_t slot = dec[1];
            int16_t steps = (int16_t)((uint16_t)dec[2] | ((uint16_t)dec[3] << 8));
            if (modd_pg_turn((uint32_t)idx, (uint32_t)slot, (int32_t)steps)) {
                ptb[0] = DBG_D_BAD;
                dbg_reply(cmd, seq, ptb, 1);
            } else {
                int32_t val = modd_pg_slot_value((uint32_t)idx, (uint32_t)slot);
                ptb[n++] = DBG_D_OK;
                ptb[n++] = idx;
                ptb[n++] = slot;
                ptb[n++] = (uint8_t)(val & 0xFF);
                ptb[n++] = (uint8_t)((val >> 8) & 0xFF);
                dbg_reply(cmd, seq, ptb, n);
            }
        } else {
            ptb[0] = DBG_D_BAD;
            dbg_reply(cmd, seq, ptb, 1);
        }
        return 1;
    }

#ifdef CONFIG_DEBUG_LOG_BUF
    case DBG_D_LOG_TEXT: {
        static uint8_t ltb[220];
        uint32_t n = 0, i, start, count;
        count = modd_log_count < MODD_LOG_LINES ? modd_log_count : MODD_LOG_LINES;
        start = modd_log_count - count;
        ltb[n++] = DBG_D_OK;
        dbg_wr32(ltb + n, modd_log_total); n += 4;
        dbg_wr32(ltb + n, count); n += 4;
        for (i = start; i < start + count && n < sizeof ltb - 2u; i++)
            n = dbg_strcpy(ltb, n, sizeof ltb, modd_log_line(i));
        dbg_reply(cmd, seq, ltb, n);
        return 1;
    }
#endif

#ifdef CONFIG_LLM
    case DBG_D_LLM: {
        static uint8_t llb[200];
        uint32_t n = 0;
        const struct llm_data *d = llm_get();
        llb[n++] = DBG_D_OK;
        llb[n++] = (uint8_t)llm_busy();
        llb[n++] = (uint8_t)d->valid;
        llb[n++] = (uint8_t)d->error;
        llb[n++] = (uint8_t)llm_state;
        llb[n++] = (uint8_t)http_busy();
        if (d->valid && d->text_len > 0)
            n = dbg_strcpy(llb, n, sizeof llb, d->text);
        else
            n = dbg_strcpy(llb, n, sizeof llb, "");
        dbg_reply(cmd, seq, llb, n);
        return 1;
    }
    case DBG_D_LLM_GEN: {
        uint8_t st;
        char prompt[48];
        uint32_t pn = 0, i;
        for (i = 0; i < len && dec[i] && pn < sizeof prompt - 1u; i++)
            prompt[pn++] = (char)dec[i];
        prompt[pn] = 0;
        st = llm_generate(pn > 0 ? prompt : "hello") == 0 ? DBG_D_OK : DBG_D_BAD;
        dbg_reply(cmd, seq, &st, 1);
        return 1;
    }
#endif

#ifdef CONFIG_RPC
    /* Chunked JSON: serialize into rpc_tx_static on offset 0, then serve
     * 256-byte chunks.  The buffer is 2 KB (RPC_TX_MAX), big enough for any
     * single page's data.  rpc_tx_static is not concurrently used: the HTTP
     * and SysEx paths never overlap in this cooperative scheduler. */

    case DBG_D_PAGE_DATA: {
        static uint8_t cb[257];
        uint32_t off = len >= 4u ? dbg_rd32(dec) : 0;
        uint32_t total, chunk, i;
        uint32_t pidx = (dbg_page_target < nav_npage) ? dbg_page_target : nav_cur;
        if (off == 0 && nav_npage) {
            struct rpc_tx *tx = &rpc_tx_static;
            rpc_tx_init(tx);
            rpc_tx_char(tx, '{');
            rpc_tx_key_uint(tx, "modal", nav_modal != 0 ? 1u : 0u);
            rpc_tx_char(tx, ',');
            api_page_fields_json(tx, pidx);
            rpc_tx_char(tx, '}');
        }
        total = rpc_tx_static.len;
        if (off >= total || !nav_npage) {
            cb[0] = DBG_D_OK;
            dbg_wr32(cb + 1, total);
            dbg_reply(cmd, seq, cb, 5);
            return 1;
        }
        chunk = total - off;
        if (chunk > 252u) chunk = 252u;
        cb[0] = DBG_D_OK;
        dbg_wr32(cb + 1, total);
        for (i = 0; i < chunk; i++)
            cb[5 + i] = (uint8_t)rpc_tx_static.buf[off + i];
        dbg_reply(cmd, seq, cb, 5u + chunk);
        return 1;
    }
#endif /* CONFIG_RPC */

#ifdef CONFIG_RPC_INPUT
    case DBG_D_PARAM_PAGE: {
        static uint8_t cb[257];
        uint8_t idx = len >= 1u ? dec[0] : 0;
        uint32_t off = len >= 5u ? dbg_rd32(dec + 1) : 0;
        uint32_t total, chunk, i, n, k;
        if (off == 0) {
            modd_card_t c[4];
            struct rpc_tx *tx = &rpc_tx_static;
            rpc_tx_init(tx);
            n = modd_pg_read((uint32_t)idx, c, 4);
            rpc_tx_char(tx, '{');
            rpc_tx_key_str(tx, "title", modd_pg_title((uint32_t)idx));
            rpc_tx_char(tx, ',');
            rpc_tx_key_uint(tx, "index", (uint32_t)idx);
            rpc_tx_char(tx, ',');
            rpc_tx_raw(tx, "\"cards\":[");
            for (k = 0; k < n; k++) {
                if (k) rpc_tx_char(tx, ',');
                rpc_tx_char(tx, '{');
                rpc_tx_key_str(tx, "label", c[k].label);
                rpc_tx_char(tx, ',');
                rpc_tx_key_str(tx, "text", c[k].text);
                rpc_tx_char(tx, ',');
                rpc_tx_key_int(tx, "value", c[k].value);
                rpc_tx_char(tx, ',');
                rpc_tx_key_int(tx, "min", c[k].min);
                rpc_tx_char(tx, ',');
                rpc_tx_key_int(tx, "max", c[k].max);
                rpc_tx_char(tx, '}');
            }
            rpc_tx_raw(tx, "]}");
        }
        total = rpc_tx_static.len;
        if (off >= total) {
            cb[0] = DBG_D_OK;
            dbg_wr32(cb + 1, total);
            dbg_reply(cmd, seq, cb, 5);
            return 1;
        }
        chunk = total - off;
        if (chunk > 252u) chunk = 252u;
        cb[0] = DBG_D_OK;
        dbg_wr32(cb + 1, total);
        for (i = 0; i < chunk; i++)
            cb[5 + i] = (uint8_t)rpc_tx_static.buf[off + i];
        dbg_reply(cmd, seq, cb, 5u + chunk);
        return 1;
    }
#endif

    default:
        return 0;
    }
}

#endif /* CONFIG_DEBUG_DAP */
