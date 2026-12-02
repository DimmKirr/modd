#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Dmitry Kireev (@DimmKirr)
"""API: TLS handshake against real OpenRouter.

Boots modd_core_emu (CONFIG_LLM=y, CONFIG_TLS) with real internet access and
triggers an LLM generation.  With the configured API key OpenRouter returns
HTTP 200 (or 401 when the key is empty).

A successful TLS handshake + HTTP response proves the full chain works:
  DNS -> TCP -> BearSSL TLS 1.2 -> HTTP POST -> OpenRouter response
"""
import sys
import time
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from api_fixtures import ApiTestCase


class TestTlsOpenRouter(ApiTestCase):
    """Real TLS handshake to openrouter.ai."""

    DEFCONFIG = 'modd_core_emu'
    EMU_FLAGS = ('--usb', 'ethernet', '--net', 'internet')

    def _poll_llm(self, timeout=60):
        """Poll /api/llm until valid or error."""
        deadline = time.time() + timeout
        last_state = None
        while time.time() < deadline:
            try:
                st = self.api.get('/api/llm', timeout=5)
            except Exception:
                time.sleep(2)
                continue
            state = st.get('state', -1)
            if state != last_state:
                elapsed = timeout - (deadline - time.time())
                print(f'  [{elapsed:5.1f}s] llm: state={state} valid={st.get("valid")} '
                      f'error={st.get("error")} http_busy={st.get("http_busy")}')
                last_state = state
            if st.get('valid') or st.get('error'):
                return st
            time.sleep(1)
        try:
            return self.api.get('/api/llm', timeout=5)
        except Exception:
            return None

    def test_tls_handshake_completes(self):
        """TLS handshake to openrouter.ai succeeds (HTTP response received)."""
        # Wait for weather fetch to finish and http_busy to clear
        for i in range(30):
            try:
                st = self.api.get('/api/llm', timeout=3)
                if not st.get('http_busy'):
                    break
            except Exception:
                pass
            time.sleep(1)

        time.sleep(2)

        r = self.api.get('/api/llm/generate/hello')
        self.assertEqual(r.get('rc'), 0, f'llm_generate() failed: {r}')

        st = self._poll_llm(timeout=60)

        log = self.api.get('/api/log', timeout=5)
        entries = log.get('entries', [])
        fw_log = [e for e in entries
                  if any(k in e for k in ('tls:', 'http:', 'llm:', 'net:'))]

        tls_errors = [e for e in fw_log if 'CLOSED err=' in e]
        has_handshake_done = any('handshake done' in e for e in fw_log)

        print(f'\n=== Network log ({len(fw_log)} lines) ===')
        for line in fw_log:
            print(f'  {line}')
        print(f'=== LLM status: {st} ===')

        if tls_errors:
            self.fail(f'TLS handshake failed: {tls_errors}')

        self.assertTrue(
            has_handshake_done,
            f'TLS handshake did not complete.\n'
            f'Network log:\n' + '\n'.join(fw_log))


if __name__ == '__main__':
    unittest.main()
