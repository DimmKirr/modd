#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Dmitry Kireev (@DimmKirr)
"""API: Demo page KEYBOARD screen and piano-key text modal.

Navigates to DEMO, switches to the KEYBOARD screen (index 7), opens the
piano-key keyboard via OCT+, types text via key input, confirms, and takes
screenshots at each step to verify the overlay renders correctly.

Build: task modd:build:modd_core_emu.  Run:
    uv run pytest tests/ui/shells/modd/api/api_demo_keyboard_test.py -x -v
"""
import os
import sys
import time
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[4]))
sys.path.insert(0, str(Path(__file__).resolve().parents[4] / 'ui'))
from api_fixtures import ApiTestCase
from lcd_checks import _ocr_text


class DemoKeyboardTest(ApiTestCase):

    def close_modal(self):
        """Close any open modal (keyboard) so the next test starts clean."""
        try:
            r = self.api.get('/api/page')
            if r.get('modal'):
                self.api.tap('oct+')
                time.sleep(0.5)
        except Exception:
            pass

    def tearDown(self):
        self.close_modal()
        super().tearDown()

    def goto_demo(self):
        r = self.api.goto('DEMO')
        self.assertTrue(r['ok'])
        self.assertEqual(r['page'], 'DEMO')

    def select_screen(self, index):
        """Turn SELECT encoder to reach a specific demo screen."""
        self.api.enc('select', index)
        time.sleep(0.3)

    def open_keyboard(self):
        """Navigate to DEMO/KEYBOARD screen and open the keyboard modal."""
        self.goto_demo()
        self.select_screen(7)
        time.sleep(0.3)
        self.api.tap('oct+')
        time.sleep(1.0)
        r = self.api.get('/api/page')
        self.assertTrue(r.get('modal'), 'keyboard modal not open')
        self.assertEqual(r.get('page'), 'DEMO')

    def test_01_navigate_to_keyboard_screen(self):
        """Navigate to DEMO page and switch to KEYBOARD screen (index 7)."""
        self.goto_demo()
        self.screenshot('demo-initial')

        self.select_screen(7)
        time.sleep(0.3)
        self.screenshot('demo-keyboard-screen')
        self.assertAlive()

    def test_02_open_keyboard_modal(self):
        """OCT+ on KEYBOARD screen opens the piano-key text modal."""
        self.open_keyboard()
        img = self.screenshot('demo-keyboard-opened')
        ocr = _ocr_text(img)
        self.assertTrue(len(ocr) > 0,
                        'keyboard modal screenshot OCR returned empty — overlay may not be rendering')
        self.assertAlive()

    def test_03_type_and_confirm(self):
        """Type 'ab' via piano keys and confirm with OCT+."""
        self.open_keyboard()
        self.screenshot('demo-kbd-before-typing')

        self.api.key_tap(53)      # a
        time.sleep(0.3)
        self.api.key_tap(54)      # b
        time.sleep(0.5)
        self.screenshot('demo-kbd-typed-ab')

        self.api.tap('oct+')
        time.sleep(0.5)
        r = self.api.get('/api/page')
        self.assertFalse(r.get('modal', False), 'keyboard should close on confirm')
        self.screenshot('demo-kbd-after-confirm')
        self.assertAlive()

    def test_04_keyboard_layer_switch(self):
        """ALGO encoder switches keyboard layers (abc -> ABC -> 123 -> sym)."""
        self.open_keyboard()
        self.screenshot('demo-kbd-layer0-abc')

        self.api.enc('algorithm', 1)
        time.sleep(0.5)
        self.screenshot('demo-kbd-layer1-ABC')

        self.api.enc('algorithm', 1)
        time.sleep(0.5)
        self.screenshot('demo-kbd-layer2-123')

        self.api.enc('algorithm', 1)
        time.sleep(0.5)
        self.screenshot('demo-kbd-layer3-sym')

        self.api.tap('oct+')
        time.sleep(0.5)
        self.assertAlive()


if __name__ == '__main__':
    unittest.main()
