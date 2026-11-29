#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Dmitry Kireev (@DimmKirr)
"""API: TLS handshake — real BearSSL handshake against a local HTTPS server.

Boots modd_emu_tls (CONFIG_MODD_REPOSITORY_URL = "https://127.0.0.1:8443/"),
starts a local HTTPS mock server with a self-signed cert, and triggers
CHECK UPDATE.  The firmware performs a full TLS 1.2 handshake (BearSSL →
lwIP TCP → emulator NAT → host HTTPS server) and receives the index.json
response over the encrypted channel.

This tests the entire tls.c integration: BearSSL engine buffers under real
load, the no-verify X.509 key extraction, async handshake state machine,
record encrypt/decrypt through the firmware's actual code path.
"""
import json
import os
import shutil
import ssl
import subprocess
import sys
import tempfile
import threading
import time
import unittest
from http.server import HTTPServer, BaseHTTPRequestHandler
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from api_fixtures import ApiTestCase


# ---------------------------------------------------------------------------
# HTTPS mock server with self-signed cert
# ---------------------------------------------------------------------------

_INDEX_JSON = json.dumps({
    'version': 1,
    'updated': '2026-11-29T10:00:00Z',
    'builds': [{
        'id': 'tls-test-1.0',
        'name': 'TLS Test 1.0',
        'version': 'v1.0.0',
        'channel': 'stable',
        'file': 'builds/dev/test.fwsc',
        'size': 1024,
        'sha256': '',
        'created': '2026-11-29T10:00:00Z',
    }],
}).encode()


class _Handler(BaseHTTPRequestHandler):
    """Minimal HTTPS handler: serves index.json for the OTA check."""

    def log_message(self, fmt, *args):
        pass

    def do_GET(self):
        path = self.path.split('?')[0]
        if path == '/index.json':
            self.send_response(200)
            self.send_header('Content-Type', 'application/json')
            self.send_header('Content-Length', str(len(_INDEX_JSON)))
            self.send_header('Connection', 'close')
            self.end_headers()
            self.wfile.write(_INDEX_JSON)
        else:
            self.send_response(404)
            self.send_header('Content-Length', '0')
            self.send_header('Connection', 'close')
            self.end_headers()


def _generate_self_signed_cert(certfile, keyfile):
    """Generate a self-signed EC P-256 certificate (matches the ECDHE_ECDSA cipher suite)."""
    subprocess.run([
        'openssl', 'req', '-x509', '-newkey', 'ec',
        '-pkeyopt', 'ec_paramgen_curve:prime256v1',
        '-keyout', str(keyfile), '-out', str(certfile),
        '-days', '1', '-nodes',
        '-subj', '/CN=127.0.0.1',
        '-addext', 'subjectAltName=IP:127.0.0.1',
    ], check=True, capture_output=True, timeout=30)


class MockHttpsServer:
    """HTTPS server with self-signed cert for TLS handshake testing."""

    def __init__(self, port=8443):
        self.port = port
        self._tmpdir = None
        self._server = None
        self._thread = None

    def start(self):
        self._tmpdir = tempfile.mkdtemp(prefix='tls_test_cert_')
        certfile = Path(self._tmpdir) / 'cert.pem'
        keyfile = Path(self._tmpdir) / 'key.pem'
        _generate_self_signed_cert(certfile, keyfile)

        ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        ctx.minimum_version = ssl.TLSVersion.TLSv1_2
        ctx.load_cert_chain(certfile=str(certfile), keyfile=str(keyfile))

        self._server = HTTPServer(('0.0.0.0', self.port), _Handler)
        self._server.socket = ctx.wrap_socket(
            self._server.socket, server_side=True)
        self._thread = threading.Thread(
            target=self._server.serve_forever, daemon=True)
        self._thread.start()

    def stop(self):
        if self._server:
            self._server.shutdown()
            self._thread.join(timeout=5)
            self._server = None
        if self._tmpdir:
            import shutil
            shutil.rmtree(self._tmpdir, ignore_errors=True)
            self._tmpdir = None


# ---------------------------------------------------------------------------
# Test
# ---------------------------------------------------------------------------

def _create_fat32_disk(path, size_mb=4):
    """Create a minimal FAT32 disk image."""
    subprocess.run(['truncate', '-s', f'{size_mb}M', str(path)], check=True)
    subprocess.run(['mkfs.fat', str(path)], check=True, capture_output=True)


class TestTlsHandshake(ApiTestCase):
    """TLS handshake: firmware performs a real BearSSL TLS handshake over the network."""

    DEFCONFIG = 'modd_emu_tls'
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
        cls._https_server = MockHttpsServer(port=8443)
        cls._https_server.start()

        cls._disk_dir = Path(tempfile.mkdtemp(prefix='tls_test_disk_'))
        cls._disk_img = cls._disk_dir / 'usb.img'
        _create_fat32_disk(cls._disk_img)

        cls.EMU_FLAGS = cls._make_emu_flags()
        super().setUpClass()

    @classmethod
    def tearDownClass(cls):
        super().tearDownClass()
        if cls._https_server:
            cls._https_server.stop()
        if cls._disk_dir and cls._disk_dir.is_dir():
            shutil.rmtree(cls._disk_dir, ignore_errors=True)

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

    def _trigger_check_update(self):
        data = self._goto_system()
        row = self._find_update_row(data)
        if row > 0:
            self.api.enc('algorithm', row)
        mark = self.api.log_mark()
        self.api.tap('oct+', settle=False)
        return mark

    def test_tls_handshake_completes(self):
        """CHECK UPDATE over HTTPS → TLS handshake succeeds → firmware receives HTTP 200."""
        mark = self._trigger_check_update()

        # The TLS handshake blocks the main loop for ~15s on the emulated CPU,
        # so the REST API is unreachable during that time.  Catch timeouts.
        deadline = time.time() + 90
        handshake_ok = False
        http_ok = False
        tls_error = False

        while time.time() < deadline:
            try:
                lines = self.api.log_since(mark)
            except Exception:
                time.sleep(2)
                continue
            for line in lines:
                if 'tls: handshake done' in line:
                    handshake_ok = True
                if 'http: done' in line:
                    http_ok = True
                if 'ota: releases=' in line:
                    http_ok = True
                if 'tls: handshake err=' in line:
                    tls_error = True
            if handshake_ok or http_ok or tls_error:
                break
            time.sleep(1)

        try:
            lines = self.api.log_since(mark)
        except Exception:
            lines = []
        tls_lines = [l for l in lines if 'tls:' in l or 'ota:' in l or 'http:' in l]

        if tls_error:
            self.fail(f'TLS handshake failed: {tls_lines}')

        self.assertTrue(handshake_ok or http_ok,
                        f'Expected TLS handshake or HTTP completion in log. Got: {tls_lines}')

    def test_tls_handshake_then_http_response(self):
        """After TLS handshake, the HTTP layer receives and parses the response."""
        mark = self._trigger_check_update()

        deadline = time.time() + 90
        http_ok = False

        while time.time() < deadline:
            try:
                lines = self.api.log_since(mark)
            except Exception:
                time.sleep(2)
                continue
            if any('http: done' in l for l in lines):
                http_ok = True
                break
            if any('ota: releases=' in l for l in lines):
                http_ok = True
                break
            if any('tls: handshake err=' in l for l in lines):
                tls_lines = [l for l in lines if 'tls:' in l]
                self.fail(f'TLS handshake failed: {tls_lines}')
            time.sleep(1)

        try:
            lines = self.api.log_since(mark)
        except Exception:
            lines = []
        tls_lines = [l for l in lines if 'tls:' in l or 'ota:' in l or 'http:' in l]

        self.assertTrue(http_ok,
                        f'Expected "http: done" after TLS handshake. '
                        f'Log: {tls_lines}')


if __name__ == '__main__':
    unittest.main()
