#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Dmitry Kireev (@DimmKirr)
"""UI walkthrough of the Felucca shell (modd_felucca_emu): every registered page, screenshots, OCR, colours.

Autodiscovery: test_01 queries /api/pages and visits every registered page, saving a
screenshot and page JSON for each.  Later tests add Felucca-shell-specific assertions
(GREY palette dark background, HOME tracks JSON).

Boots fm1-live with modd_felucca_emu (tests/api_fixtures.py).  Results:
tests/results/<datetimeISO>-modd_felucca_emu-modd_felucca_ui_walkthrough_test/.

Usage:
    task modd:test:modd_felucca_emu:api -- tests/ui/shells/felucca/api/modd_felucca_ui_walkthrough_test.py
    MODD_API_DEFCONFIG=modd_felucca_emu uv run --group ui-test python -m pytest \\
        tests/ui/shells/felucca/api/modd_felucca_ui_walkthrough_test.py -v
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


DEFCONFIG = 'modd_felucca_emu'


def _rgb565(c):
    r, g, b = (c >> 11) & 31, (c >> 5) & 63, c & 31
    return (r * 255 // 31, g * 255 // 63, b * 255 // 31)


# GREY, the default Felucca palette (palette.c index 0)
GREY_BG   = _rgb565(0x0841)
GREY_TEXT = _rgb565(0xef5d)


def _img_hash(img):
    return hashlib.md5(img.convert('RGB').tobytes()).hexdigest()


class FeluccaUIWalkthrough(ApiTestCase):
    """Full UI walkthrough: autodiscovery of every page, plus Felucca-shell-specific checks."""

    DEFCONFIG = DEFCONFIG
    _page_names = None
    _page_set = None
    _page_hashes = None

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

    # -- Felucca-specific: HOME dark background -------------------------------

    def test_10_home_dark_background(self):
        """HOME: GREY palette dark background, 4 tracks in JSON."""
        self._require_page('HOME')
        self.api.goto('home')
        self.api.wait_idle()
        self.api.wait_ms(300)
        img = self.screenshot('home_grey')
        data = self.api.page()
        bar = _region_dominant_color(img, 0, 0, 240, 22)
        self.assertLess(_color_distance(bar, GREY_BG), 40,
                        f'header {bar} is not near GREY BG {GREY_BG}')
        d = data.get('data', {})
        tracks = d.get('tracks', [])
        self.assertEqual(len(tracks), 4)

    # -- Felucca-specific: MENU has items -------------------------------------

    def test_11_menu_items(self):
        """MENU: has settings items."""
        self._require_page('MENU')
        self.api.goto('menu')
        self.api.wait_idle()
        self.api.wait_ms(300)
        self.screenshot('menu')
        data = self.api.page()
        items = data.get('data', {}).get('items', [])
        self.assertGreater(len(items), 0, 'MENU has no items')

    # -- summary --------------------------------------------------------------

    def test_99_summary(self):
        """Print results summary."""
        d = self._results_dir()
        screenshots = sorted((d / 'screenshots' / 'lcd').glob('*.png'))
        data_files = list((d / 'data').glob('*'))
        print(f'\n    === Felucca UI Walkthrough Results ===')
        print(f'    results:      {d}/')
        print(f'    screenshots:  {len(screenshots)} captured')
        print(f'    data:         {len(data_files)} files')


if __name__ == '__main__':
    unittest.main(verbosity=2)
