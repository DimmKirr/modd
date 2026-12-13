#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Dmitry Kireev (@DimmKirr)
"""Generate subset LVGL Montserrat fonts with only the codepoints the firmware uses.

Runs `npx lv_font_conv` per font size with a curated codepoint list.
Output: build/<defconfig>/gen/modd/modd_font_{10,14,20}.c

Font sources (Montserrat-Medium.ttf from Google Fonts, fa-solid-900.ttf from
Font Awesome 5 Free) are downloaded on first run to tools/codegen/fonts/.
"""
import hashlib
import os
import subprocess
import sys
import urllib.request
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
FONTS_DIR = ROOT / 'tools' / 'codegen' / 'fonts'

FONT_SOURCES = {
    'Montserrat-Medium.ttf': {
        'url': 'https://github.com/JulietaUla/Montserrat/raw/master/fonts/ttf/Montserrat-Medium.ttf',
        'sha256': None,
    },
    'fa-solid-900.ttf': {
        'url': 'https://use.fontawesome.com/releases/v5.15.4/webfonts/fa-solid-900.ttf',
        'sha256': None,
    },
}

MONTSERRAT = FONTS_DIR / 'Montserrat-Medium.ttf'
FA_SOLID = FONTS_DIR / 'fa-solid-900.ttf'

# --- Codepoint specifications per font size ---

# Font 20: large titles (BPM, LFO shape, ARP mode, scale desc, weather temp,
# about name, LLM notes).  Only needs ASCII letters, digits, and a few symbols.
RANGE_20 = '0x20,0x23,0x2D-0x2F,0x30-0x39,0x41-0x5A,0x61-0x7A'

# Font 14: body text / default.  Needs full printable ASCII (keyboard, LLM
# responses, WiFi SSIDs, filenames) + 7 FontAwesome icons for LV_SYMBOL_*.
RANGE_14_TEXT = '0x20-0x7E'
# LV_SYMBOL FA codepoints used in the modd shell:
#   AUDIO=0xF001  OK=0xF00C  CLOSE=0xF00D  DRIVE=0xF01C
#   PLAY=0xF04B   STOP=0xF04D  WIFI=0xF1EB
RANGE_14_FA = '0xF001,0xF00C,0xF00D,0xF01C,0xF04B,0xF04D,0xF1EB'

# Font 10: small captions, keyboard key labels, header icons, card values.
# Full printable ASCII + same FA icons (settings rows, header disk icon, home play/stop).
RANGE_10_TEXT = '0x20-0x7E'
RANGE_10_FA = RANGE_14_FA


def _ensure_fonts():
    """Download font source files if not already present."""
    FONTS_DIR.mkdir(parents=True, exist_ok=True)
    for name, info in FONT_SOURCES.items():
        path = FONTS_DIR / name
        if path.exists() and path.stat().st_size > 1000:
            continue
        print(f'gen_lvgl_fonts: downloading {name}...')
        req = urllib.request.Request(info['url'], headers={'User-Agent': 'gen_lvgl_fonts'})
        with urllib.request.urlopen(req) as resp, open(path, 'wb') as f:
            f.write(resp.read())
        if not path.exists() or path.stat().st_size < 1000:
            raise SystemExit(f'gen_lvgl_fonts: failed to download {name} from {info["url"]}')


def generate(outdir: Path, force: bool = False) -> list[Path]:
    """Generate the three subset fonts.  Returns the list of .c paths created."""
    _ensure_fonts()
    outdir.mkdir(parents=True, exist_ok=True)
    specs = [
        ('modd_font_20', 20, [(MONTSERRAT, RANGE_20)]),
        ('modd_font_14', 14, [(MONTSERRAT, RANGE_14_TEXT), (FA_SOLID, RANGE_14_FA)]),
        ('modd_font_10', 10, [(MONTSERRAT, RANGE_10_TEXT), (FA_SOLID, RANGE_10_FA)]),
    ]
    created = []
    for name, size, font_ranges in specs:
        out = outdir / f'{name}.c'
        if out.exists() and not force:
            created.append(out)
            continue
        cmd = [
            'npx', 'lv_font_conv',
            '--bpp', '4',
            '--size', str(size),
            '--format', 'lvgl',
            '--no-compress', '--no-prefilter',
            '--lv-font-name', name,
            '-o', str(out),
        ]
        for font_path, ranges in font_ranges:
            cmd += ['--font', str(font_path), '--range', ranges]
        try:
            rel = out.relative_to(ROOT)
        except ValueError:
            rel = out
        print(f'gen_lvgl_fonts: {name} ({size}px) -> {rel}')
        r = subprocess.run(cmd, capture_output=True, text=True, timeout=60)
        if r.returncode != 0:
            print(f'  FAILED: {r.stderr.strip()}', file=sys.stderr)
            raise SystemExit(f'gen_lvgl_fonts: lv_font_conv failed for {name}')
        created.append(out)
    return created


def main():
    import argparse
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('outdir', help='Output directory (e.g. build/<dc>/gen/modd)')
    ap.add_argument('--force', action='store_true', help='Regenerate even if files exist')
    args = ap.parse_args()
    outdir = Path(args.outdir)
    files = generate(outdir, force=args.force)
    for f in files:
        print(f'  {f}')


if __name__ == '__main__':
    main()
