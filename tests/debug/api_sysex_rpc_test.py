#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Dmitry Kireev (@DimmKirr)
"""E2E: SysEx RPC commands over USB-MIDI in the fm1-live emulator.

Sends real SysEx frames through fm1-live's --shot --usb mode
(FM1_USB_SEND), parses the replies from stdout.  This tests the full
firmware dispatch chain in debug_dap.c: pack7/unpack7, CRC, the switch
cases and their replies — the same path hardware uses.

Also tests the ModdClient + HttpTransport against the same emulator
build via the REST API (the firmware functions are shared).
"""
import os
import re
import struct
import subprocess
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import io_log  # noqa: E402

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools' / 'build'))
sys.path.insert(0, str(ROOT / 'tools' / 'device'))
import fm1_paths  # noqa: E402
from fm1_paths import FM1_LIVE  # noqa: E402
from hbdeploy import frame, parse  # noqa: E402

FWSC = fm1_paths.fwsc_path(os.environ.get('MODD_API_DEFCONFIG', 'modd_core_emu'))
REPLY_RE = re.compile(r'\[\s*\d+\s*ms\]\s*usb in:\s+((?:[0-9a-f]{2}\s*)+)', re.I)


def _sysex_frame(cmd, payload=b""):
    return frame(cmd, 0, payload)


def _run_sysex(entries, shot_ms=5000):
    """Run fm1-live --shot with FM1_USB_SEND entries, return parsed replies.

    entries: list of (time_ms, sysex_bytes)
    Returns: list of (cmd, seq, payload) from parse().
    """
    if not FWSC.is_file():
        raise unittest.SkipTest(f'Firmware not built: {FWSC}')
    if not FM1_LIVE.is_file():
        raise unittest.SkipTest(f'fm1-live not found: {FM1_LIVE}')
    usb_send = ';'.join(f'{t}:{data.hex()}' for t, data in entries)
    flags = ['--usb']
    flags += fm1_paths.flash_size_args(FWSC, flags)
    cmd = [str(FM1_LIVE), '--fwsc', str(FWSC), '--shot', str(shot_ms)] + flags
    env = {**os.environ, 'FM1_USB_SEND': usb_send, 'FM1_NO_PLAY': '1',
           'DISPLAY': os.environ.get('DISPLAY', ':99')}
    r = subprocess.run(cmd, capture_output=True, text=True, timeout=120, env=env, cwd=str(ROOT))
    replies = []
    for m in REPLY_RE.finditer(r.stdout):
        hex_bytes = bytes.fromhex(m.group(1).replace(' ', ''))
        p = parse(hex_bytes)
        if p is not None:
            replies.append(p)
    return replies, r.stdout, r.stderr


class SysExProtocolTest(unittest.TestCase):
    """SysEx RPC commands through the full firmware USB-MIDI path.

    Each test sends one command per --shot run because USB MIDI device mode
    is only active during the boot phase (~773ms to ~2138ms in the emulator),
    and the firmware processes one SysEx at a time with ~490ms latency.
    """

    def _one(self, cmd_id, payload=b"", shot_ms=3000):
        """Send one SysEx command at t=1000ms (inside the USB window), return the reply."""
        replies, stdout, stderr = _run_sysex(
            [(1000, _sysex_frame(cmd_id, payload))], shot_ms=shot_ms)
        self.assertGreater(len(replies), 0,
                           f'No reply for cmd 0x{cmd_id:02x}.\n'
                           f'stdout: {stdout[-500:]}\nstderr: {stderr[-500:]}')
        return replies[0]

    def test_info(self):
        cmd, seq, payload = self._one(0x36)
        self.assertEqual(cmd, 0x36)
        self.assertEqual(payload[0], 0x00)
        nul = payload.find(b'\x00', 1)
        self.assertGreater(nul, 1, 'version string missing')
        version = payload[1:nul].decode('utf-8')
        self.assertTrue(version, 'empty version')
        uptime = struct.unpack_from('<I', payload, nul + 1)[0]
        self.assertGreater(uptime, 0, 'uptime should be > 0')

    def test_page_query(self):
        cmd, seq, payload = self._one(0x32, b'\x00')
        self.assertEqual(cmd, 0x32)
        self.assertEqual(payload[0], 0x00)
        page = payload[1:].split(b'\x00')[0].decode('utf-8')
        self.assertTrue(page)

    def test_page_navigate(self):
        cmd, seq, payload = self._one(0x32, b'menu\x00')
        self.assertEqual(cmd, 0x32)
        self.assertEqual(payload[0], 0x00)
        page = payload[1:].split(b'\x00')[0].decode('utf-8')
        self.assertIn(page.upper(), ('MENU', 'HOME'))

    def test_track(self):
        cmd, seq, payload = self._one(0x35)
        self.assertEqual(cmd, 0x35)
        self.assertEqual(payload[0], 0x00)
        self.assertGreaterEqual(len(payload), 5)
        engine_name = payload[4:].split(b'\x00')[0].decode('utf-8')
        self.assertTrue(engine_name)

    def test_param_read(self):
        cmd, seq, payload = self._one(0x34, b'\x00\x00')
        self.assertEqual(cmd, 0x34)
        self.assertEqual(payload[0], 0x00)
        self.assertGreaterEqual(len(payload), 5)

    def test_input_encoder(self):
        cmd, seq, payload = self._one(0x33, b'\x02\x00\x06\x01\x00')
        self.assertEqual(cmd, 0x33)
        self.assertEqual(payload[0], 0x00)


class ModdClientHttpTest(unittest.TestCase):
    """ModdClient + HttpTransport against the running emulator."""

    @classmethod
    def setUpClass(cls):
        if not FWSC.is_file():
            raise unittest.SkipTest(f'Firmware not built: {FWSC}')
        if not FM1_LIVE.is_file():
            raise unittest.SkipTest(f'fm1-live not found: {FM1_LIVE}')
        from api_fixtures import Fm1Live, _free_port
        sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
        flags = ['--usb', 'ethernet', '--net', 'internet']
        flags += fm1_paths.flash_size_args(FWSC, flags)
        cls.emu = Fm1Live(FWSC, flags,
                          io_log.results_dir('api_sysex_rpc_test') / 'fm1-live-client.log')
        cls.api = cls.emu.start()

    @classmethod
    def tearDownClass(cls):
        if cls.emu:
            cls.emu.stop()

    def _client(self):
        from modd_client import ModdClient, HttpTransport
        return ModdClient(HttpTransport(base=f'http://127.0.0.1:{self.emu.port}'))

    def test_info(self):
        c = self._client()
        r = c.info()
        self.assertIn('version', r)
        self.assertIn('uptime_ms', r)

    def test_page_query_and_navigate(self):
        c = self._client()
        r = c.page()
        self.assertIn('page', r)
        c.page('menu')
        r = c.page()
        self.assertEqual(r['page'], 'MENU')
        c.page('home')

    def test_track(self):
        c = self._client()
        r = c.track()
        self.assertIn('track', r)
        self.assertIn('engine', r)

    def test_param(self):
        c = self._client()
        r = c.param(0)
        self.assertIn('title', r)

    def test_button(self):
        c = self._client()
        r = c.button('home')
        self.assertIn('ok', r)

    def test_encoder(self):
        c = self._client()
        r = c.encoder('select', 1)
        self.assertIn('ok', r)

    def test_screenshot(self):
        c = self._client()
        img = c.screenshot()
        self.assertEqual(img.size, (240, 240))


if __name__ == '__main__':
    unittest.main()
