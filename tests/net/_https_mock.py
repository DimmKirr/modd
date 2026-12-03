#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Dmitry Kireev (@DimmKirr)
"""Shared HTTPS mock server for tests that need TLS on port 8443.

Both the TLS handshake test and the LLM test boot dev_tls_emu which has
the repository URL baked to https://127.0.0.1:8443/.  This module runs a
single server instance so the port is never double-bound.
"""
import json
import shutil
import ssl
import subprocess
import tempfile
import threading
from http.server import HTTPServer, BaseHTTPRequestHandler
from pathlib import Path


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

_MOCK_LLM_RESPONSE = {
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
    """Serves the OTA index (GET) and chat completions (POST)."""
    last_post_body = None
    last_auth = None

    def log_message(self, fmt, *args):
        return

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

        length = int(self.headers.get('Content-Length', 0))
        body = self.rfile.read(length) if length else b''
        _Handler.last_post_body = body

        try:
            json.loads(body)
        except (json.JSONDecodeError, ValueError):
            self._respond(400, json.dumps({'error': 'bad json'}).encode())
            return

        self._respond(200, json.dumps(_MOCK_LLM_RESPONSE).encode())

    def _respond(self, code, body):
        self.send_response(code)
        self.send_header('Content-Type', 'application/json')
        self.send_header('Content-Length', str(len(body)))
        self.send_header('Connection', 'close')
        self.end_headers()
        self.wfile.write(body)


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
    """HTTPS server with self-signed cert for TLS tests."""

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
            shutil.rmtree(self._tmpdir, ignore_errors=True)
            self._tmpdir = None


_server_instance = None
_server_lock = threading.Lock()


def get_https_server(port=8443):
    """Return the shared MockHttpsServer, starting it on first call."""
    global _server_instance
    with _server_lock:
        if _server_instance is None:
            _server_instance = MockHttpsServer(port=port)
            _server_instance.start()
            import atexit
            atexit.register(_server_instance.stop)
        return _server_instance
