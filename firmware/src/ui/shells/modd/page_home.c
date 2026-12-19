// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Dmitry Kireev (@DimmKirr)
/* HOME: the four tracks and the selected one, via canvas draw calls from home_read() (ui/page_data.c).
 *
 *   cards     T1..T4: engine and preset; the selected track's in its colour, gauge full
 *   transport play / stop / record and the tempo
 *   track     "T2 ANALOG" in the track's colour; preset, key, scale and octave under it
 *   level     a bar in the track's colour
 *   envelope  attack, decay, sustain, release as a line
 *   version   the firmware's
 *
 * SELECT picks the track (stops at T1 and T4); the note keys play it (with audio). */

static const char *const HOME_NOTE_NAMES[] = {
    "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"
};

static const char *const HOME_SCALE_NAMES[] = {
    "Chrom", "Major", "Minor", "Penta", "Blues", "Dorian",
    "Mixol", "Lydian", "Phryg", "Locr", "Harm", "Melod"
};

#define HOME_ENV_W 224
#define HOME_ENV_H 24

static struct {
    char     bpm[8], track[40], detail[40];
    uint8_t  playing, rec;
    int32_t  level;
    int32_t  ex[5], ey[5];
} lvt_home;

static void lvt_home_show(void)
{
    home_data_t d;
    uint32_t k, s;
    home_read(&d);
    s = d.selected < NTRK ? d.selected : 0;

    for (k = 0; k < NTRK; k++) {
        char lbl[4], pstr[4];
        cv_snprintf(lbl, sizeof lbl, "T%u", (unsigned)(k + 1u));
        cv_snprintf(pstr, sizeof pstr, "P%02u", (unsigned)(d.preset[k] % 100u));
        lvt_card_set(k, lbl, d.engine_name[k], pstr,
                     k == s ? lvt_pal.trk_c[k] : lvt_pal.mid, k == s ? 1000 : -1);
    }

    lvt_home.rec = d.rec ? 1 : 0;
    lvt_home.playing = d.playing ? 1 : 0;
    cv_snprintf(lvt_home.bpm, sizeof lvt_home.bpm, "%u", (unsigned)d.bpm);

    cv_snprintf(lvt_home.track, sizeof lvt_home.track, "T%u %s", (unsigned)(s + 1u), d.engine_name[s]);
    cv_snprintf(lvt_home.detail, sizeof lvt_home.detail, "P%02u  %s %s  O%s%d",
                (unsigned)(d.preset[s] % 100u),
                HOME_NOTE_NAMES[d.root % 12u], d.scale < 12u ? HOME_SCALE_NAMES[d.scale] : "?",
                d.oct > 0 ? "+" : d.oct < 0 ? "-" : "", d.oct < 0 ? -d.oct : d.oct);

    lvt_home.level = d.level > 100 ? 100 : d.level < 0 ? 0 : d.level;

    /* the envelope: A, D, a quarter of sustain, R */
    {
        int32_t bw = HOME_ENV_W, bh = HOME_ENV_H;
        int32_t aw = d.atk * bw / 400, dw = d.dec * bw / 400, sw = bw / 4;
        int32_t sh = bh * d.sus / 100, rw = d.rel * bw / 400;
        if (aw < 4) aw = 4;
        if (dw < 4) dw = 4;
        if (rw < 4) rw = 4;
        if (aw + dw + sw + rw > bw) aw = dw = sw = rw = bw / 4;
        lvt_home.ex[0] = 0;                 lvt_home.ey[0] = bh;
        lvt_home.ex[1] = aw;                lvt_home.ey[1] = 0;
        lvt_home.ex[2] = aw + dw;           lvt_home.ey[2] = bh - sh;
        lvt_home.ex[3] = aw + dw + sw;      lvt_home.ey[3] = bh - sh;
        lvt_home.ex[4] = aw + dw + sw + rw; lvt_home.ey[4] = bh;
    }
}

static void lvt_home_draw(void)
{
    uint32_t s, k;
    uint16_t pc = lvt_home.playing ? lvt_pal.primary : lvt_pal.dim;
    lvt_cards_draw();
    for (s = 0; s < 6u; s++) {
        int32_t oy = -(int32_t)(s * CV_STRIP_H);
        int32_t x;
        cv_begin(CV_W, CV_STRIP_H, lvt_pal.bg);
        /* transport: a dot while recording, else play / stop */
        if (lvt_home.rec)
            cv_rrect(8, oy + 8, 10, 10, 5, lvt_pal.rec, lvt_pal.bg);
        else
            cv_text_draw(8, oy + 6, &cv_font_14, pc, lvt_pal.bg, lvt_home.playing ? ">" : "X");
        x = cv_text_draw(26, oy + 3, &cv_font_20, pc, lvt_pal.bg, lvt_home.bpm);
        lvt_caption_draw(x + 6, oy + 12, "BPM");
        lvt_rule_draw(oy + 30);

        cv_text_draw(6, oy + 36, &cv_font_14, lvt_pal.primary, lvt_pal.bg, lvt_home.track);
        cv_text_draw(6, oy + 54, &cv_font_10, lvt_pal.mid, lvt_pal.bg, lvt_home.detail);

        /* level bar */
        cv_rect(6, oy + 72, (int32_t)CV_W - 12, 3, lvt_pal.line);
        if (lvt_home.level > 0)
            cv_rect(6, oy + 72, ((int32_t)CV_W - 12) * lvt_home.level / 100, 3, lvt_pal.primary);

        /* envelope */
        for (k = 0; k + 1u < 5u; k++)
            cv_line(8 + lvt_home.ex[k], oy + 84 + lvt_home.ey[k],
                    8 + lvt_home.ex[k + 1u], oy + 84 + lvt_home.ey[k + 1u], lvt_pal.dim);

        lvt_caption_draw(6, oy + 126, CONFIG_FIRMWARE_VERSION);
        cv_blit(0, LVT_BODY_Y + LVT_CARDS_H + s * CV_STRIP_H);
        cv_swap_buf();
    }
}

static void lvt_home_enter(void)
{
    lvt_footer("", "modd", "");
    lvt_home_show();
}

#ifdef CONFIG_AUDIO_FELUCCA_STACK_INCLUDED
/* upstream Felucca: HOME K1-K4 map to the current engine's knob[] params,
 * or T1-T4 P_LEVEL when sys_settings.home_view == 1 (LEVELS mode). */
static int lvt_home_engine_knob(uint32_t k, int32_t clicks)
{
    if (sys_settings.home_view == 1) {
        track_t *t = modd_trk(k < NTRK ? k : 0);
        int16_t v = t->p[P_LEVEL] + (int16_t)clicks;
        if (v < 0) v = 0;
        if (v > 127) v = 127;
        t->p[P_LEVEL] = v;
        return 1;
    }
    track_t *t = modd_trk(modd_sel());
    const engine_t *e = ENGINES[t->eng_req % NENGINES];
    uint32_t pid = e->knob[k & 3u];
    if (pid >= P_COUNT) return 0;
    const param_desc_t *d = &TP[pid];
    int16_t v = modd_param(t, pid);
    v += (int16_t)clicks;
    if (v < d->min) v = d->min;
    if (v > d->max) v = d->max;
    modd_param_set(t, pid, v);
    return 1;
}
static int lvt_home_k1(int32_t c) { return lvt_home_engine_knob(0, c); }
static int lvt_home_k2(int32_t c) { return lvt_home_engine_knob(1, c); }
static int lvt_home_k3(int32_t c) { return lvt_home_engine_knob(2, c); }
static int lvt_home_k4(int32_t c) { return lvt_home_engine_knob(3, c); }
static const ctl_slot_t HOME_CONTROLS_FEL[] = {
    { ENC_K1, P_COUNT, 0, 0, 1, 0, "ENG1", lvt_home_k1 },
    { ENC_K2, P_COUNT, 0, 0, 1, 0, "ENG2", lvt_home_k2 },
    { ENC_K3, P_COUNT, 0, 0, 1, 0, "ENG3", lvt_home_k3 },
    { ENC_K4, P_COUNT, 0, 0, 1, 0, "ENG4", lvt_home_k4 },
};
#define HOME_CONTROLS HOME_CONTROLS_FEL
#define HOME_NCONTROLS 4
#else
static int lvt_home_select(int32_t clicks)
{
    int32_t s = (int32_t)modd_sel() + clicks;
    if (s < 0) s = 0;
    if (s >= (int32_t)NTRK) s = (int32_t)NTRK - 1;
    modd_sel_set((uint32_t)s);
    return 1;
}
static const ctl_slot_t HOME_CONTROLS_ARR[] = {
    { ENC_SELECT, P_COUNT, 0, NTRK - 1, 1, 0, "TRK", lvt_home_select },
};
#define HOME_CONTROLS HOME_CONTROLS_ARR
#define HOME_NCONTROLS 1
#endif

#ifdef CONFIG_AUDIO
static int lvt_home_key(uint32_t note, uint32_t vel)
{
    track_t *t = modd_trk(modd_sel());
    if (vel)
        trk_note_on(t, note, vel);
    else
        trk_note_off(t, note);
    return 1;
}
#endif

static const modd_page_t PAGE_HOME = {
    .name   = "HOME",
    .title  = "modd",
    .view   = VIEW_HOME,
    .flags  = PAGEF_HOME,
    .enter  = lvt_home_enter,
    .status = lvt_home_show,
    .draw   = lvt_home_draw,
    .controls  = HOME_CONTROLS,
    .ncontrols = HOME_NCONTROLS,
#ifdef CONFIG_AUDIO
    .key    = lvt_home_key,
#endif
    .help_text =
#ifdef CONFIG_AUDIO_FELUCCA_STACK_INCLUDED
        "K1-K4   Engine knobs / T1-T4 levels\n"
        "SELECT  BPM\n"
        "ALGO    Track 1-4\n"
        "PRESET  Sound\n"
#else
        "SELECT  Track 1-4\n"
#endif
        "HOME hold  Settings\n"
        "GLO hold   Log",
};
