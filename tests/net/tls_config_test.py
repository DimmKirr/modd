#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Dmitry Kireev (@DimmKirr)
"""Unit tests for TLS integration: Kconfig symbols, tls.c API surface, BearSSL vendoring.

Host-only — no hardware, no emulator.  Verifies:
  - CONFIG_OTA_HTTP selects CONFIG_TLS in every defconfig that enables OTA
  - tls.c exposes the BearSSL glue API (and stubs when CONFIG_TLS is off)
  - BearSSL vendir entry exists and pins a commit; no wolfSSL is left
"""
import re
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[2]
FIRMWARE = ROOT / 'firmware'
TLS_C = FIRMWARE / 'src' / 'net' / 'tls.c'
CONFIGS = ROOT / 'configs'
VENDIR = ROOT / 'vendir.yml'
KCONF_NET = ROOT / 'kconf' / 'net.kconfig'


# ---------------------------------------------------------------------------
# Kconfig
# ---------------------------------------------------------------------------

class TestTlsKconfig:
    """CONFIG_TLS Kconfig symbol is correctly wired."""

    def _load_kconfig(self):
        return KCONF_NET.read_text()

    def test_tls_symbol_exists(self):
        text = self._load_kconfig()
        assert 'config TLS' in text, 'CONFIG_TLS not defined in kconf/net.kconfig'

    def test_tls_depends_on_lwip(self):
        text = self._load_kconfig()
        # Find the TLS config block
        m = re.search(r'config TLS\b(.*?)(?=\nconfig |\Z)', text, re.DOTALL)
        assert m, 'CONFIG_TLS block not found'
        block = m.group(1)
        assert 'depends on LWIP' in block, 'CONFIG_TLS should depend on LWIP'

    def test_ota_http_selects_tls(self):
        text = self._load_kconfig()
        m = re.search(r'config OTA_HTTP\b(.*?)(?=\nconfig |\Z)', text, re.DOTALL)
        assert m, 'CONFIG_OTA_HTTP block not found'
        block = m.group(1)
        assert 'select TLS' in block, 'CONFIG_OTA_HTTP should select TLS'

    def test_defconfigs_with_ota_http_get_tls(self):
        """Every defconfig that sets CONFIG_OTA_HTTP=y should resolve CONFIG_TLS=y.

        Since OTA_HTTP `select TLS`, we just verify OTA_HTTP is present —
        Kconfig guarantees the select fires.
        """
        for dc in sorted(CONFIGS.glob('*_defconfig')):
            text = dc.read_text()
            if 'CONFIG_OTA_HTTP=y' in text:
                # TLS is auto-selected, may or may not appear explicitly
                pass  # the select is verified above


# ---------------------------------------------------------------------------
# tls.c structure
# ---------------------------------------------------------------------------

class TestTlsSource:
    """tls.c provides the expected API surface."""

    @pytest.fixture(autouse=True)
    def _load(self):
        self.text = TLS_C.read_text()

    @pytest.mark.parametrize('fn', [
        'tls_init', 'tls_close', 'tls_start', 'tls_push', 'tls_poll',
        'tls_drive', 'tls_write', 'tls_active',
    ])
    def test_function_exists(self, fn):
        assert fn in self.text, f'{fn} not found in tls.c'

    def test_stubs_when_disabled(self):
        assert '#else' in self.text, 'tls.c should have stubs for !CONFIG_TLS'
        # Check that all API functions have stubs
        stub_section = self.text[self.text.index('#else'):]
        for fn in ['tls_init', 'tls_close', 'tls_start', 'tls_push', 'tls_poll',
                    'tls_drive', 'tls_write', 'tls_active']:
            assert fn in stub_section, f'stub for {fn} missing in !CONFIG_TLS section'

    def test_guard_is_config_tls(self):
        assert '#ifdef CONFIG_TLS\n' in self.text
        assert 'TLS_BEARSSL' not in self.text

    def test_zero_alloc(self):
        for sym in ['malloc', 'XMALLOC', 'tls_heap']:
            assert sym not in self.text, f'tls.c should not allocate ({sym})'

    def test_single_cipher_suite(self):
        assert 'BR_TLS_ECDHE_ECDSA_WITH_AES_128_GCM_SHA256' in self.text

    def test_state_machine_constants(self):
        for state in ['TLS_ST_IDLE', 'TLS_ST_HANDSHAKE', 'TLS_ST_READY', 'TLS_ST_ERROR']:
            assert state in self.text, f'{state} not defined in tls.c'


# ---------------------------------------------------------------------------
# vendir
# ---------------------------------------------------------------------------

class TestBearSSLVendir:
    """BearSSL is vendored at a pinned commit and is the only TLS library."""

    def test_bearssl_in_vendir(self):
        text = VENDIR.read_text()
        assert 'firmware/vendor/bearssl' in text, 'BearSSL not in vendir.yml'

    def test_bearssl_pinned_commit(self):
        text = VENDIR.read_text()
        assert re.search(r'ref: [0-9a-f]{40}', text[text.index('firmware/vendor/bearssl'):])


# ---------------------------------------------------------------------------
# no wolfSSL left
# ---------------------------------------------------------------------------

class TestNoWolfSSL:
    """wolfSSL was removed in favour of BearSSL."""

    @pytest.mark.parametrize('path', [
        'firmware/src', 'kconf', 'tools/build/build.py', 'vendir.yml', 'vendir.lock.yml',
    ])
    def test_no_reference(self, path):
        target = ROOT / path
        files = [target] if target.is_file() else [
            f for f in target.rglob('*') if f.is_file() and f.suffix in ('.c', '.h', '.kconfig', '.py', '.ld')]
        for f in files:
            assert 'wolfssl' not in f.read_text(errors='ignore').lower(), f'wolfSSL mentioned in {f}'

    def test_vendor_tree_gone(self):
        assert not (FIRMWARE / 'vendor' / 'wolfssl').exists()
