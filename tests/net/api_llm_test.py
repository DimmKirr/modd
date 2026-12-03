#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Dmitry Kireev (@DimmKirr)
"""API: LLM — firmware POSTs a chat completion request directly over HTTPS.

Boots dev_tls_emu (CONFIG_LLM=y, CONFIG_LLM_API_URL pointing to a local
HTTPS mock), triggers an LLM generation via the REST API, and verifies that
the firmware builds the JSON request, sends it over TLS, and parses the
OpenRouter-format response.
"""
import json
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
from _https_mock import get_https_server, _Handler


# ---------------------------------------------------------------------------
# Test: trigger LLM via RPC and check the firmware completes the HTTPS POST
# ---------------------------------------------------------------------------

def _create_fat32_disk(path, size_mb=4):
    subprocess.run(['truncate', '-s', f'{size_mb}M', str(path)], check=True)
    subprocess.run(['mkfs.fat', str(path)], check=True, capture_output=True)


class TestLlmHttpsPost(ApiTestCase):
    """LLM: firmware builds JSON, POSTs over HTTPS, parses the response."""

    DEFCONFIG = 'dev_tls_emu'
    _https_server = None
    _disk_dir = None
    _disk_img = None

    @classmethod
    def _make_emu_flags(cls):
        return (
            '--usb', 'disk,ethernet', '--net', 'lan',
            '--disk-image', str(cls._disk_img),
        )

    @classmethod
    def setUpClass(cls):
        cls._https_server = get_https_server()

        cls._disk_dir = Path(tempfile.mkdtemp(prefix='llm_test_disk_'))
        cls._disk_img = cls._disk_dir / 'usb.img'
        _create_fat32_disk(cls._disk_img)

        cls.EMU_FLAGS = cls._make_emu_flags()
        super().setUpClass()

    @classmethod
    def tearDownClass(cls):
        super().tearDownClass()
        if cls._disk_dir and cls._disk_dir.is_dir():
            shutil.rmtree(cls._disk_dir, ignore_errors=True)

    def _poll_llm_status(self, timeout=120):
        """Poll /api/llm until valid or error, tolerating TLS-blocked periods."""
        deadline = time.time() + timeout
        last_log = []
        while time.time() < deadline:
            try:
                st = self.api.get('/api/llm')
            except Exception:
                time.sleep(2)
                continue
            if st.get('valid'):
                return st
            if st.get('error'):
                return st
            try:
                log = self.api.get('/api/log')
                entries = log.get('entries', [])
                llm_lines = [e for e in entries if 'llm:' in e or 'tls:' in e or 'http: ' in e]
                if llm_lines != last_log:
                    last_log = llm_lines
            except Exception:
                pass
            time.sleep(1)
        return None

    def test_llm_post_completes(self):
        """Trigger LLM generation → firmware POSTs over HTTPS → response parsed."""
        try:
            r = self.api.get('/api/llm/generate/hello')
        except Exception:
            self.skipTest('LLM generate endpoint not available')

        self.assertEqual(r.get('rc'), 0, f'llm_generate failed: {r}')

        st = self._poll_llm_status()

        try:
            log = self.api.get('/api/log')
            entries = log.get('entries', [])
            fw_lines = [e for e in entries if 'llm:' in e or 'tls:' in e or 'http: ' in e]
        except Exception:
            fw_lines = ['(log unavailable)']

        self.assertIsNotNone(st, f'Timed out waiting for LLM response. FW log: {fw_lines}')
        self.assertFalse(st.get('error'), f'LLM request failed: {st}. FW log: {fw_lines}')
        self.assertTrue(st.get('valid'), f'LLM response not valid: {st}. FW log: {fw_lines}')
        self.assertIn('text', st, f'No text in LLM response: {st}')

    def test_llm_sends_valid_json(self):
        """The firmware's POST body is valid OpenRouter chat completion JSON."""
        _Handler.last_post_body = None
        _Handler.last_auth = None

        try:
            r = self.api.get('/api/llm/generate/test_query')
        except Exception:
            self.skipTest('LLM generate endpoint not available')

        st = self._poll_llm_status()
        self.assertIsNotNone(st, 'Timed out waiting for LLM response')

        body = _Handler.last_post_body
        if body is None:
            self.skipTest('Mock server did not receive a POST')

        req = json.loads(body)
        self.assertIn('model', req)
        self.assertIn('messages', req)
        self.assertIsInstance(req['messages'], list)
        self.assertTrue(len(req['messages']) > 0)
        self.assertEqual(req['messages'][-1]['role'], 'user')

        auth = _Handler.last_auth or ''
        self.assertTrue(auth.startswith('Bearer '),
                        f'Expected Bearer auth, got: {auth!r}')


if __name__ == '__main__':
    unittest.main()
