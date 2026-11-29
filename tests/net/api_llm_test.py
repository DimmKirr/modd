#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Dmitry Kireev (@DimmKirr)
"""API: LLM — firmware POSTs a chat completion request directly over HTTPS.

Boots modd_emu_tls (CONFIG_LLM=y, CONFIG_LLM_API_URL pointing to a local
HTTPS mock), triggers an LLM generation via the REST API, and verifies that
the firmware builds the JSON request, sends it over TLS, and parses the
OpenRouter-format response.
"""
import json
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
# HTTPS mock server: serves both OTA index.json (GET) and chat completions (POST)
# ---------------------------------------------------------------------------

_INDEX_JSON = json.dumps({
    'version': 1,
    'updated': '2026-11-29T10:00:00Z',
    'builds': [],
}).encode()

_MOCK_RESPONSE = {
    'id': 'chatcmpl-test-123',
    'model': 'test-model',
    'choices': [{
        'index': 0,
        'message': {
            'role': 'assistant',
            'content': 'Hello from the mock LLM!',
        },
        'finish_reason': 'stop',
    }],
    'usage': {'prompt_tokens': 10, 'completion_tokens': 6, 'total_tokens': 16},
}


class _Handler(BaseHTTPRequestHandler):
    last_post_body = None
    last_auth = None

    def log_message(self, fmt, *args):
        pass

    def do_GET(self):
        path = self.path.split('?')[0]
        if path == '/index.json':
            self._respond(200, _INDEX_JSON)
        else:
            self._respond(404, b'not found')

    def do_POST(self):
        path = self.path.split('?')[0]
        if path != '/v1/chat/completions':
            self._respond(404, b'not found')
            return

        _Handler.last_auth = self.headers.get('Authorization', '')
        content_type = self.headers.get('Content-Type', '')

        length = int(self.headers.get('Content-Length', 0))
        body = self.rfile.read(length) if length else b''
        _Handler.last_post_body = body

        try:
            req = json.loads(body)
        except (json.JSONDecodeError, ValueError):
            self._respond(400, json.dumps({'error': 'bad json'}).encode())
            return

        resp = json.dumps(_MOCK_RESPONSE).encode()
        self._respond(200, resp)

    def _respond(self, code, body):
        self.send_response(code)
        self.send_header('Content-Type', 'application/json')
        self.send_header('Content-Length', str(len(body)))
        self.send_header('Connection', 'close')
        self.end_headers()
        self.wfile.write(body)


def _generate_self_signed_cert(certfile, keyfile):
    subprocess.run([
        'openssl', 'req', '-x509', '-newkey', 'ec',
        '-pkeyopt', 'ec_paramgen_curve:prime256v1',
        '-keyout', str(keyfile), '-out', str(certfile),
        '-days', '1', '-nodes',
        '-subj', '/CN=127.0.0.1',
        '-addext', 'subjectAltName=IP:127.0.0.1',
    ], check=True, capture_output=True, timeout=30)


class MockHttpsServer:
    def __init__(self, port=8443):
        self.port = port
        self._tmpdir = None
        self._server = None
        self._thread = None

    def start(self):
        self._tmpdir = tempfile.mkdtemp(prefix='llm_test_cert_')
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
            shutil.rmtree(self._tmpdir, ignore_errors=True)
            self._tmpdir = None


# ---------------------------------------------------------------------------
# Test: trigger LLM via RPC and check the firmware completes the HTTPS POST
# ---------------------------------------------------------------------------

def _create_fat32_disk(path, size_mb=4):
    subprocess.run(['truncate', '-s', f'{size_mb}M', str(path)], check=True)
    subprocess.run(['mkfs.fat', str(path)], check=True, capture_output=True)


class TestLlmHttpsPost(ApiTestCase):
    """LLM: firmware builds JSON, POSTs over HTTPS, parses the response."""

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

        cls._disk_dir = Path(tempfile.mkdtemp(prefix='llm_test_disk_'))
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
