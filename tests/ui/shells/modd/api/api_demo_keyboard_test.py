#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Dmitry Kireev (@DimmKirr)
"""API: Demo page KEYBOARD screen and piano-key text modal.

Navigates to DEMO, switches to the KEYBOARD screen (index 7), opens the
piano-key keyboard via OCT+, types text via key input, confirms, and takes
screenshots at each step to verify the overlay renders correctly.

Build: task modd:build:modd_emu.  Run:
    uv run pytest tests/ui/shells/modd/api/api_demo_keyboard_test.py -x -v
"""
import os
import sys
import time
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[4]))
from api_fixtures import ApiTestCase


class DemoKeyboardTest(ApiTestCase):

    def goto_demo(self):
        r = self.api.goto('DEMO')
        self.assertTrue(r['ok'])
        self.assertEqual(r['page'], 'DEMO')
        self.api.wait_for(
            lambda: self.api.page()['page'] == 'DEMO',
            timeout=10, poll=0.5, what='page DEMO')

    def select_screen(self, index):
        """Turn SELECT encoder to reach a specific demo screen."""
        self.api.enc('select', index)
        time.sleep(0.3)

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
        self.goto_demo()
        self.select_screen(7)
        time.sleep(0.3)

        self.api.tap('oct+')
        time.sleep(0.5)
        self.screenshot('demo-keyboard-opened')
        self.assertAlive()

    def test_03_type_and_confirm(self):
        """Type 'Hi' via piano keys and confirm with OCT+."""
        self.goto_demo()
        self.select_screen(7)
        time.sleep(0.3)

        self.api.tap('oct+')
        time.sleep(0.5)
        self.screenshot('demo-kbd-before-typing')

        # Type 'Hi' — first clear existing text by backspacing,
        # or just type over. The prefill is "Hello FM-1!" and cursor
        # starts at end. We'll just append 'AB' to verify text entry.
        # In abc layer: 'a'=index 0 -> note 53, 'b'=index 1 -> note 54
        self.api.key_tap(53)      # a
        time.sleep(0.2)
        self.api.key_tap(54)      # b
        time.sleep(0.3)
        self.screenshot('demo-kbd-typed-ab')

        # OCT+ confirms
        self.api.tap('oct+')
        time.sleep(0.5)
        self.screenshot('demo-kbd-after-confirm')
        self.assertAlive()

    def test_04_keyboard_layer_switch(self):
        """OCT- switches keyboard layers (abc -> ABC -> 123 -> sym)."""
        self.goto_demo()
        self.select_screen(7)
        time.sleep(0.3)

        self.api.tap('oct+')
        time.sleep(0.5)
        self.screenshot('demo-kbd-layer0-abc')

        # OCT- switches to next layer
        self.api.tap('oct-')
        time.sleep(0.3)
        self.screenshot('demo-kbd-layer1-ABC')

        self.api.tap('oct-')
        time.sleep(0.3)
        self.screenshot('demo-kbd-layer2-123')

        self.api.tap('oct-')
        time.sleep(0.3)
        self.screenshot('demo-kbd-layer3-sym')

        # confirm and exit
        self.api.tap('oct+')
        time.sleep(0.5)
        self.assertAlive()


if __name__ == '__main__':
    unittest.main()
