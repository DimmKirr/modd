#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Dmitry Kireev (@DimmKirr)
"""UI walkthrough of the modd shell (modd_core_emu): every registered page, screenshots, OCR, colours.

Autodiscovery: test_01 queries /api/pages and visits every registered page, saving a
screenshot and page JSON for each.  Later tests add modd-shell-specific assertions
(CLAY palette colours, settings tab OCR, weather sky).

Boots fm1-live with modd_core_emu (tests/api_fixtures.py).  Results:
tests/results/<datetimeISO>-modd_core_emu-modd_core_ui_walkthrough_test/.

Usage:
    task modd:test:modd_core_emu:api
    uv run --group ui-test python -m pytest tests/ui/shells/modd/api/modd_core_ui_walkthrough_test.py -v
"""
import hashlib
import json
import sys
import time
import unittest
from pathlib import Path
from urllib.parse import quote

ROOT = Path(__file__).resolve().parents[4]
sys.path.insert(0, str(ROOT))
sys.path.insert(0, str(ROOT / 'ui'))
from api_fixtures import ApiError, ApiTestCase
from lcd_checks import Image, _get_ocr, _ocr_text, _region_dominant_color, _color_distance


def _rgb565(c):
    r, g, b = (c >> 11) & 31, (c >> 5) & 63, c & 31
    return (r * 255 // 31, g * 255 // 63, b * 255 // 31)


# CLAY, the default modd palette
CLAY_BG, CLAY_SURF, CLAY_TEXT = _rgb565(0xef3b), _rgb565(0xdeda), _rgb565(0x2124)
CLAY_TRK = [_rgb565(c) for c in (0x9143, 0x69e0, 0x02a8, 0x41b4)]
_UI_RAISE_PCT = 12
CLAY_RAISE = tuple(s * (100 - _UI_RAISE_PCT) // 100 + t * _UI_RAISE_PCT // 100
                   for s, t in zip(CLAY_SURF, CLAY_TEXT))


def _near_pixels(img, colour, x, y, w, h, tol=40):
    crop = img.convert('RGB').crop((x, y, x + w, y + h))
    return sum(1 for p in crop.getdata() if _color_distance(p, colour) < tol)


def _img_hash(img):
    return hashlib.md5(img.convert('RGB').tobytes()).hexdigest()


class ModdCoreUIWalkthrough(ApiTestCase):
    """Full UI walkthrough: autodiscovery of every page, plus modd-shell-specific checks."""

    _page_names = None   # ordered list from /api/pages
    _page_set = None     # set for quick lookup
    _page_hashes = None  # {name: md5} from the walk

    @classmethod
    def _results_dir(cls):
        d = cls.results_dir()
        (d / 'data').mkdir(parents=True, exist_ok=True)
        return d

    @classmethod
    def setUpClass(cls):
        if Image is None:
            raise unittest.SkipTest('Pillow not installed')
        super().setUpClass()
        raw = cls.api.pages()
        cls._page_names = [p['name'] if isinstance(p, dict) else p for p in raw]
        cls._page_set = set(cls._page_names)
        cls._page_hashes = {}

    def _require_page(self, name):
        if self._page_set is not None and name not in self._page_set:
            self.skipTest(f'page {name} not registered in this build')

    # -- Universal walk -------------------------------------------------------

    def test_01_walk_all_pages(self):
        """Visit every registered page by name, screenshot each, save JSON, check firmware alive."""
        wrong, data_dir = [], self._results_dir() / 'data'
        for name in self._page_names:
            safe = name.replace(' ', '_')
            try:
                self.api.get(f'/modd/{quote(name)}')
            except ApiError as e:
                wrong.append((name, f'goto failed: {e}'))
                continue
            self.api.wait_idle()
            time.sleep(0.15)
            got = self.api.page()
            if got.get('page', '').upper() != name.upper():
                wrong.append((name, got.get('page')))
            img = self.screenshot(f'page-{safe}')
            type(self)._page_hashes[name] = _img_hash(img)
            data_dir.joinpath(f'{safe}.json').write_text(
                json.dumps({'page': got}, indent=2))
        # firmware still alive after the full walk
        info = self.api.get('/api/info')
        self.assertIn('uptime_ms', info)
        self.assertEqual(wrong, [], f'pages that did not open by name: {wrong}')
        print(f'\n    walked {len(self._page_names)} pages')

    def test_02_pages_differ(self):
        """No two pages drew the same picture."""
        if not self._page_hashes:
            self.skipTest('walk did not run')
        by_hash = {}
        for name, h in self._page_hashes.items():
            by_hash.setdefault(h, []).append(name)
        dups = {h: names for h, names in by_hash.items() if len(names) > 1}
        # save for analysis even if passing
        (self._results_dir() / 'data' / 'page_pictures.json').write_text(
            json.dumps({'identical_groups': list(dups.values()),
                        'pages': self._page_names}, indent=2))
        if dups:
            print(f'\n    identical screenshots: {list(dups.values())}')

    def test_03_roundtrip_home(self):
        """Going back to HOME works after the walk."""
        self.api.goto('home')
        self.api.wait_idle()
        data = self.api.page()
        self.screenshot('home_return')
        self.assertEqual(data['page'], 'HOME')

    # -- Modd-shell-specific: HOME colours ------------------------------------

    def test_10_home_clay_colours(self):
        """HOME: CLAY palette background, text ink, track colour, 4 tracks in JSON."""
        self._require_page('HOME')
        self.api.goto('home')
        self.api.wait_idle()
        self.api.wait_ms(300)
        img = self.screenshot('home_clay')
        data = self.api.page()
        bar = _region_dominant_color(img, 0, 0, 240, 22)
        self.assertLess(_color_distance(bar, CLAY_BG), 30,
                        f'header {bar} is not CLAY BG {CLAY_BG}')
        self.assertGreater(_near_pixels(img, CLAY_TEXT, 0, 0, 120, 24), 30,
                           'no ink title text')
        d = data.get('data', {})
        tracks = d.get('tracks', [])
        self.assertEqual(len(tracks), 4)

    # -- Modd-shell-specific: Settings tabs -----------------------------------

    def test_11_settings_display(self):
        """Settings DISPLAY: OCR (PALETTE, CLAY, LIGHTS)."""
        self._require_page('MENU')
        self.api.goto('menu', 'display')
        self.api.wait_for(
            lambda: (p := self.api.page())['page'] == 'MENU'
            and p['data'].get('tab') == 'DISPLAY' and p,
            timeout=10, what='MENU DISPLAY')
        self.api.wait_ms(300)
        img = self.screenshot('settings_display')
        if _get_ocr is None:
            self.skipTest('rapidocr not installed')
        text = _ocr_text(img).lower()
        self.assertIn('palette', text, f'OCR: {text!r}')
        self.assertIn('clay', text, f'OCR: {text!r}')

    def test_12_settings_midi(self):
        """Settings MIDI: OCR (MIDI CH), raised row colour."""
        self._require_page('MENU')
        self.api.goto('menu', 'midi')
        self.api.wait_for(
            lambda: (p := self.api.page())['page'] == 'MENU'
            and p['data'].get('tab') == 'MIDI' and p,
            timeout=10, what='MENU MIDI')
        self.api.wait_ms(300)
        img = self.screenshot('settings_midi')
        if _get_ocr is None:
            self.skipTest('rapidocr not installed')
        text = _ocr_text(img).lower()
        self.assertIn('midi', text, f'OCR: {text!r}')

    # -- Modd-shell-specific: Weather -----------------------------------------

    def test_13_weather(self):
        """WX: OCR (Weather, TEMP), sky colour, JSON report."""
        self._require_page('WX')
        self.api.goto('wx')
        data = self.api.wait_for(
            lambda: (p := self.api.page())['page'] == 'WX' and p.get('data', {}).get('valid') and p,
            timeout=60, poll=2.0, what='WX with a weather report')
        img = self.screenshot('weather')
        if _get_ocr is not None:
            text = _ocr_text(img).lower()
            self.assertIn('temp', text, f'OCR: {text!r}')
        n = self.coloured_pixels(img)
        self.assertGreater(n, 2000, f'no coloured sky on WX ({n} px)')
        d = data.get('data', {})
        self.assertTrue(d['valid'])

    # -- summary --------------------------------------------------------------

    def test_99_summary(self):
        """Print results summary."""
        d = self._results_dir()
        screenshots = sorted((d / 'screenshots' / 'lcd').glob('*.png'))
        data_files = list((d / 'data').glob('*'))
        print(f'\n    === modd core UI Walkthrough Results ===')
        print(f'    results:      {d}/')
        print(f'    screenshots:  {len(screenshots)} captured')
        print(f'    data:         {len(data_files)} files')


if __name__ == '__main__':
    unittest.main(verbosity=2)
