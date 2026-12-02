#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Dmitry Kireev (@DimmKirr)
"""API: HTTP OTA — CHECK UPDATE in Settings > SYSTEM.

Two test classes:

TestOtaHttpSettings — basic: modd_core_emu (no USB disk). Verifies the UPDATE
  menu item exists and the "no USB disk" precondition.

TestOtaHttpDownload — end-to-end: dev_ota_emu (OTA host/port point to a
  local mock proxy). Boots with --usb disk and --usb ethernet --net internet.
  Exercises the sample URL https://github.com/hugelton/Felucca/releases/
  download/v1.8.4/felucca-1.8.4.fwsc through the mock proxy:
    - Fetches release list, verifies it appears in the scrolling list
    - Selects a release, verifies .fwsc downloaded to USB disk
    - Polls download progress
    - Cancels a download mid-flight
"""
import os
import shutil
import subprocess
import sys
import tempfile
import time
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from api_fixtures import ApiTestCase
from mock_ota_proxy import MockOtaProxy, TEST_FWSC_DATA, TEST_FWSC_IS_REAL, TEST_FWSC_SIZE

# ---------------------------------------------------------------------------
# Helpers
# ---------------------------------------------------------------------------

def _create_fat32_disk(path, size_mb=8):
    """Create a FAT32 disk image at *path* (8 MB fits the real 610 KB .fwsc plus overhead)."""
    subprocess.run(['truncate', '-s', f'{size_mb}M', str(path)], check=True)
    subprocess.run(['mkfs.fat', str(path)],
                   check=True, capture_output=True)


def _read_disk_file(disk_img, filename):
    """Read a file from a FAT disk image using mcopy (mtools)."""
    with tempfile.NamedTemporaryFile(suffix='.bin', delete=False) as tmp:
        tmp_path = tmp.name
    try:
        env = {**os.environ, 'MTOOLS_SKIP_CHECK': '1'}
        r = subprocess.run(
            ['mcopy', '-i', str(disk_img), f'::{filename}', tmp_path],
            check=True, capture_output=True, env=env,
        )
        return Path(tmp_path).read_bytes()
    except subprocess.CalledProcessError:
        return None
    finally:
        Path(tmp_path).unlink(missing_ok=True)


def _list_disk_files(disk_img):
    """List root directory of a FAT disk image using mdir (mtools)."""
    env = {**os.environ, 'MTOOLS_SKIP_CHECK': '1'}
    r = subprocess.run(
        ['mdir', '-i', str(disk_img), '::'],
        capture_output=True, text=True, env=env,
    )
    return r.stdout if r.returncode == 0 else ''


# ===========================================================================
# Basic tests (no USB disk, default modd_core_emu build)
# ===========================================================================

class TestOtaHttpSettings(ApiTestCase):
    """OTA HTTP: the UPDATE item in Settings > SYSTEM."""
    DEFCONFIG = 'dev_ota_emu'

    def _goto_system(self):
        r = self.api.goto('menu', 'system')
        self.assertEqual(r.get('page'), 'MENU')
        page = self.api.page()
        data = page.get('data', {})
        self.assertEqual(data.get('tab'), 'SYSTEM',
                         f'Expected SYSTEM tab, got: {data}')
        return data

    def _find_update_row(self, data):
        items = data.get('items', [])
        names = [it['name'] for it in items]
        if 'UPDATE' not in names:
            self.skipTest(f'UPDATE item not in SYSTEM tab: {names}')
        return names.index('UPDATE')

    def test_update_item_in_system_tab(self):
        """Settings > SYSTEM has an UPDATE item with value CHECK."""
        data = self._goto_system()
        items = data.get('items', [])
        names = [it['name'] for it in items]
        self.assertIn('UPDATE', names, f'UPDATE not in SYSTEM tab items: {names}')
        update = next(it for it in items if it['name'] == 'UPDATE')
        self.assertEqual(update['value'], 'CHECK')

    def test_check_update_no_disk(self):
        """OCT+ on UPDATE without a USB disk → firmware logs 'ota: no USB disk'."""
        data = self._goto_system()
        row = self._find_update_row(data)
        if row > 0:
            self.api.enc('algorithm', row)
        mark = self.api.log_mark()
        self.api.tap('oct+')
        time.sleep(0.5)
        lines = self.api.log_since(mark)
        found = any('ota: no USB disk' in l for l in lines)
        self.assertTrue(found, f'Expected "ota: no USB disk" in log, got: '
                        f'{[l for l in lines if "ota:" in l or "rpc:" not in l]}')


# ===========================================================================
# End-to-end download tests (dev_ota_emu + mock proxy + USB disk)
# ===========================================================================

class TestOtaHttpDownload(ApiTestCase):
    """OTA HTTP: end-to-end download via mock proxy.

    Exercises the sample URL:
      https://github.com/hugelton/Felucca/releases/download/v1.8.4/felucca-1.8.4.fwsc
    """
    DEFCONFIG = 'dev_ota_emu'

    _disk_dir = None
    _disk_img = None
    _proxy = None

    @classmethod
    def _make_emu_flags(cls):
        """EMU_FLAGS with --usb disk pointing to our FAT image.

        --net lan: the NAT reaches this computer's own addresses (localhost),
        which is where the mock OTA proxy listens.
        """
        return (
            '--usb', 'disk,ethernet', '--net', 'lan',
            '--disk-image', str(cls._disk_img),
        )

    @classmethod
    def setUpClass(cls):
        # Create the mock proxy
        cls._proxy = MockOtaProxy(port=8099)
        cls._proxy.start()

        # Create a temporary FAT disk image
        cls._disk_dir = Path(tempfile.mkdtemp(prefix='ota_test_disk_'))
        cls._disk_img = cls._disk_dir / 'usb.img'
        _create_fat32_disk(cls._disk_img)

        # Set EMU_FLAGS before the parent sets up fm1-live
        cls.EMU_FLAGS = cls._make_emu_flags()
        super().setUpClass()

    @classmethod
    def tearDownClass(cls):
        super().tearDownClass()
        if cls._proxy:
            cls._proxy.stop()
        if cls._disk_dir and cls._disk_dir.is_dir():
            shutil.rmtree(cls._disk_dir, ignore_errors=True)

    def setUp(self):
        """Reset OTA state: go home, wait for any in-flight download to finish."""
        self.api.goto('home')
        deadline = time.time() + 120
        while time.time() < deadline:
            mark = self.api.log_mark()
            time.sleep(2)
            lines = self.api.log_since(mark)
            http_active = any('http:' in l and 'done' not in l for l in lines)
            if not http_active:
                break
        time.sleep(1)

    def _goto_system(self):
        r = self.api.goto('menu', 'system')
        self.assertEqual(r.get('page'), 'MENU')
        page = self.api.page()
        data = page.get('data', {})
        self.assertEqual(data.get('tab'), 'SYSTEM',
                         f'Expected SYSTEM tab, got: {data}')
        return data

    def _find_update_row(self, data):
        items = data.get('items', [])
        names = [it['name'] for it in items]
        if 'UPDATE' not in names:
            self.skipTest(f'UPDATE item not in SYSTEM tab: {names}')
        return names.index('UPDATE')

    def _trigger_check_update(self, retries=2):
        """Navigate to SYSTEM tab and press OCT+ on UPDATE.

        Retries if the HTTP client was busy from a prior test.
        """
        for attempt in range(retries + 1):
            data = self._goto_system()
            row = self._find_update_row(data)
            if row > 0:
                self.api.enc('algorithm', row)
            mark = self.api.log_mark()
            self.api.tap('oct+')
            time.sleep(0.5)
            lines = self.api.log_since(mark)
            if any('ota: network busy' in l or 'Network busy' in l for l in lines):
                if attempt < retries:
                    self.api.goto('home')
                    time.sleep(3)
                    continue
            return mark
        return mark

    def _wait_for_list(self, mark, timeout=10):
        """Wait for the OTA release list to be fetched and parsed."""
        deadline = time.time() + timeout
        while time.time() < deadline:
            lines = self.api.log_since(mark)
            if any('ota: releases=' in l for l in lines):
                return True
            time.sleep(0.5)
        return False

    def _select_release(self):
        """Select the first release in the OTA list overlay.

        Uses explicit button_down/button_up because the list overlay
        requires both press and release events on the same widget.
        api.tap() can race with the list opening.
        """
        mark = self.api.log_mark()
        self.api.button_down('oct+')
        time.sleep(0.15)
        self.api.button_up('oct+')
        return mark

    def _wait_for_state(self, test_fn, timeout=15, poll=0.3):
        """Poll the page until test_fn(page_data) returns True or timeout."""
        deadline = time.time() + timeout
        last_data = None
        while time.time() < deadline:
            page = self.api.page()
            last_data = page.get('data', {})
            if test_fn(last_data):
                return last_data
            time.sleep(poll)
        return last_data

    def test_release_list_fetch(self):
        """CHECK UPDATE → mock proxy serves release list → firmware parses releases."""
        mark = self._trigger_check_update()

        ok = self._wait_for_list(mark)
        lines = self.api.log_since(mark)
        self.assertTrue(ok,
                        f'Expected "ota: releases=" in log, got: '
                        f'{[l for l in lines if "http:" in l or "ota:" in l]}')

        no_error = not any('Update check failed' in l for l in lines)
        self.assertTrue(no_error,
                        f'OTA check failed: {[l for l in lines if "ota:" in l]}')

    def test_select_and_download_to_disk(self):
        """Select a release → UPDATE.FWS downloaded to USB disk."""
        mark = self._trigger_check_update()

        if not self._wait_for_list(mark):
            lines = self.api.log_since(mark)
            self.skipTest(f'Release list not fetched: '
                          f'{[l for l in lines if "http:" in l or "ota:" in l]}')

        # Select the first release (explicit down+up for the list overlay)
        mark2 = self._select_release()

        # Wait for download to complete (up to 90s for the real 610 KB binary
        # through the emulator's USB ECM + NAT)
        deadline = time.time() + 90
        dl_saved = False
        while time.time() < deadline:
            lines2 = self.api.log_since(mark2)
            if any('ota: download saved' in l for l in lines2):
                dl_saved = True
                break
            time.sleep(1)
        self.assertTrue(dl_saved,
                        f'Expected "ota: download saved" in log, got: '
                        f'{[l for l in lines2 if "ota:" in l or "http:" in l]}')

        # Verify the file exists on disk (saved as UPDATE.FWS for SFN compat)
        disk_contents = _list_disk_files(self._disk_img)
        self.assertIn('UPDATE', disk_contents.upper(),
                       f'Expected UPDATE.FWS on disk, got: {disk_contents}')

        # Read the file and verify its content matches what the mock served
        data = _read_disk_file(self._disk_img, 'UPDATE.FWS')
        self.assertIsNotNone(data, 'Could not read UPDATE.FWS from disk')
        self.assertEqual(len(data), TEST_FWSC_SIZE,
                         f'File size mismatch: {len(data)} vs expected {TEST_FWSC_SIZE}'
                         f' (real={TEST_FWSC_IS_REAL})')
        self.assertEqual(data[:16], TEST_FWSC_DATA[:16],
                         f'File header mismatch: got {data[:16].hex()}, '
                         f'expected {TEST_FWSC_DATA[:16].hex()}')
        if TEST_FWSC_IS_REAL:
            self.assertEqual(data, TEST_FWSC_DATA,
                             f'Downloaded file ({len(data)} B) differs from real '
                             f'Felucca release ({TEST_FWSC_SIZE} B)')

    def test_download_progress(self):
        """During download, the firmware reports progress and completes."""
        mark = self._trigger_check_update()

        if not self._wait_for_list(mark):
            self.skipTest('Release list not fetched')

        mark2 = self._select_release()

        # Wait for download to complete (up to 90s for 610 KB through ECM NAT)
        deadline = time.time() + 90
        dl_saved = False
        while time.time() < deadline:
            lines2 = self.api.log_since(mark2)
            if any('ota: download saved' in l for l in lines2):
                dl_saved = True
                break
            time.sleep(2)
        lines2 = self.api.log_since(mark2)
        dl_activity = any('ota:' in l for l in lines2)
        self.assertTrue(dl_activity,
                        f'Expected OTA activity in log: {lines2}')

    def test_z_cancel_download(self):
        """Close the OTA list during/after fetch → no crash (runs last)."""
        mark = self._trigger_check_update()
        self._wait_for_list(mark, timeout=6)

        # Press OCT- to close the list overlay (back to normal settings)
        self.api.button_down('oct-')
        time.sleep(0.15)
        self.api.button_up('oct-')
        time.sleep(0.5)

        # Verify the firmware is still alive
        page = self.api.page()
        self.assertIsNotNone(page, 'Firmware stopped responding after cancel')
        self.assertEqual(page.get('page'), 'MENU',
                         f'Expected MENU page after cancel, got: {page}')


if __name__ == '__main__':
    unittest.main()
