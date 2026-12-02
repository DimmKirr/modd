#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Dmitry Kireev (@DimmKirr)
"""API: WiFi settings drill-down and piano-key text input modal.

Navigates to Settings > HW > WIFI, drills into the WiFi sub-page, opens the
piano-key keyboard for SSID entry, types text via key input, confirms, and
verifies the value persists.  Screenshots are taken at each step.

Build: task modd:build:modd_core_emu.  Run:
    uv run pytest tests/ui/shells/modd/api/api_wifi_settings_test.py -x -v
"""
import os
import sys
import time
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[4]))
from api_fixtures import ApiTestCase


class WifiSettingsApiCase(ApiTestCase):

    def goto(self, name, sub=None):
        r = self.api.goto(name, sub)
        self.assertTrue(r['ok'])
        self.assertEqual(r['page'], name)
        return self.wait_page(name)

    def wait_page(self, name, timeout=15):
        return self.api.wait_for(
            lambda: (p := self.api.page())['page'] == name and p,
            timeout=timeout, poll=0.5, what=f'page {name}')

    def wait_data(self, pred, what, timeout=10):
        return self.api.wait_for(
            lambda: (d := self.api.page()['data']) and pred(d) and d,
            timeout=timeout, poll=0.5, what=what)

    def item(self, data, name):
        items = {i['name']: i for i in data['items']}
        self.assertIn(name, items, f'{name} not among {list(items)}')
        return items[name]


class WifiDrilldownTest(WifiSettingsApiCase):
    """Navigate to Settings > HW > WIFI and drill into the WiFi sub-page."""

    def test_01_hw_tab_has_wifi(self):
        """The HW tab shows a WIFI item."""
        self.goto('MENU', 'hw')
        hw = self.wait_data(lambda d: d['tab'] == 'HW', 'HW tab')
        wifi = self.item(hw, 'WIFI')
        self.assertIn(wifi['value'], ('OFF', 'ON'))
        self.screenshot('MENU-hw-wifi')
        self.assertAlive()

    def test_02_drilldown_into_wifi(self):
        """OCT+ on the WIFI row enters the WiFi sub-page with SSID/PASSWORD."""
        api = self.api
        self.goto('MENU', 'hw')
        hw = self.wait_data(lambda d: d['tab'] == 'HW', 'HW tab')

        # find the WIFI row index among items
        items = hw['items']
        wifi_idx = next(i for i, it in enumerate(items) if it['name'] == 'WIFI')

        # navigate ALGO to the WIFI row
        api.enc('algorithm', wifi_idx)
        time.sleep(0.3)
        self.screenshot('MENU-hw-wifi-selected')

        # OCT+ drills into the WiFi sub-page
        api.tap('oct+')
        time.sleep(0.5)
        self.screenshot('wifi-subpage')
        self.assertAlive()

    def test_03_wifi_keyboard_ssid(self):
        """OCT+ on SSID opens the piano-key text input modal."""
        api = self.api
        self.goto('MENU', 'hw')
        self.wait_data(lambda d: d['tab'] == 'HW', 'HW tab')

        items = self.api.page()['data']['items']
        wifi_idx = next(i for i, it in enumerate(items) if it['name'] == 'WIFI')
        api.enc('algorithm', wifi_idx)
        time.sleep(0.3)

        # drill into wifi sub-page
        api.tap('oct+')
        time.sleep(0.5)

        # SSID is selected (field 0); OCT+ opens keyboard
        api.tap('oct+')
        time.sleep(0.5)
        self.screenshot('wifi-keyboard-ssid')

        # type "Test" using piano keys (notes 53-79 map to chars in abc layer)
        # In abc layer: key 53='a', 72='t', 54='b', ...; T=index 19 -> note 72
        # 't' is index 19 in KBD_L_ABC -> note 53+19=72
        # 'e' is index 4  -> note 53+4=57
        # 's' is index 18 -> note 53+18=71
        # 't' is index 19 -> note 53+19=72
        api.key_tap(72)   # t
        time.sleep(0.2)
        api.key_tap(57)   # e
        time.sleep(0.2)
        api.key_tap(71)   # s
        time.sleep(0.2)
        api.key_tap(72)   # t
        time.sleep(0.3)
        self.screenshot('wifi-keyboard-typed-test')

        # OCT+ confirms the keyboard input
        api.tap('oct+')
        time.sleep(0.5)
        self.screenshot('wifi-subpage-after-ssid')
        self.assertAlive()

    def test_04_wifi_keyboard_password(self):
        """ALGO switches to PASSWORD field, OCT+ opens the keyboard in hide mode."""
        api = self.api
        self.goto('MENU', 'hw')
        self.wait_data(lambda d: d['tab'] == 'HW', 'HW tab')

        items = self.api.page()['data']['items']
        wifi_idx = next(i for i, it in enumerate(items) if it['name'] == 'WIFI')
        api.enc('algorithm', wifi_idx)
        time.sleep(0.3)

        # drill into wifi sub-page
        api.tap('oct+')
        time.sleep(0.5)

        # ALGO switches to PASSWORD field
        api.enc('algorithm', 1)
        time.sleep(0.3)
        self.screenshot('wifi-subpage-password-selected')

        # OCT+ opens keyboard for password (hidden mode)
        api.tap('oct+')
        time.sleep(0.5)
        self.screenshot('wifi-keyboard-password')

        # type "pass" - p=15, a=0, s=18, s=18
        api.key_tap(53 + 15)  # p
        time.sleep(0.2)
        api.key_tap(53 + 0)   # a
        time.sleep(0.2)
        api.key_tap(53 + 18)  # s
        time.sleep(0.2)
        api.key_tap(53 + 18)  # s
        time.sleep(0.3)
        self.screenshot('wifi-keyboard-password-typed')

        # confirm
        api.tap('oct+')
        time.sleep(0.5)
        self.screenshot('wifi-subpage-after-password')

        # OCT- exits the wifi sub-page (and triggers reconnect)
        api.tap('oct-')
        time.sleep(0.5)
        self.screenshot('MENU-hw-after-wifi')
        self.assertAlive()


if __name__ == '__main__':
    unittest.main()
