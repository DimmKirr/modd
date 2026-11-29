#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Dmitry Kireev (@DimmKirr)
"""Mock OTA repository for end-to-end HTTP OTA tests.

Serves index.json in the R2 repository format and firmware binaries.

The firmware sees:
  GET /index.json                        → JSON build list
  GET /builds/dev/<file>.fwsc            → binary firmware

The mock listens on 0.0.0.0:PORT so the emulator can reach it at
localhost:PORT (--net lan) from inside the NAT.

Usage:
    proxy = MockOtaProxy(port=8099)
    proxy.start()       # background thread
    ...
    proxy.stop()

The sample URL exercised is:
  https://github.com/hugelton/Felucca/releases/download/v1.8.4/felucca-1.8.4.fwsc
"""
import json
import os
import threading
import urllib.request
from pathlib import Path
from http.server import HTTPServer, BaseHTTPRequestHandler

TAG = 'v1.8.4'
ASSET_NAME = 'felucca-1.8.4.fwsc'
ASSET_PATH = f'builds/dev/{ASSET_NAME}'
REAL_ASSET_URL = f'https://github.com/hugelton/Felucca/releases/download/{TAG}/{ASSET_NAME}'
REAL_ASSET_SIZE = 610286
_CACHE_DIR = Path(os.environ.get('XDG_CACHE_HOME', Path.home() / '.cache')) / 'modd-test'
_CACHE_FILE = _CACHE_DIR / ASSET_NAME

SYNTHETIC_FWSC_SIZE = 1024
SYNTHETIC_FWSC = (b'\x9d\x92\x03\x0a' + bytes(range(256)) * 4)[:SYNTHETIC_FWSC_SIZE]


def _fetch_real_asset():
    """Download the real Felucca release binary and cache it locally."""
    if _CACHE_FILE.exists() and _CACHE_FILE.stat().st_size == REAL_ASSET_SIZE:
        return _CACHE_FILE.read_bytes()
    try:
        _CACHE_DIR.mkdir(parents=True, exist_ok=True)
        urllib.request.urlretrieve(REAL_ASSET_URL, str(_CACHE_FILE))
        data = _CACHE_FILE.read_bytes()
        if len(data) == REAL_ASSET_SIZE:
            return data
        _CACHE_FILE.unlink(missing_ok=True)
        return None
    except Exception:
        _CACHE_FILE.unlink(missing_ok=True)
        return None


def _get_test_asset():
    """Return the full real asset if available, else the synthetic fallback."""
    real = _fetch_real_asset()
    if real is not None:
        return real, len(real), True
    return SYNTHETIC_FWSC, SYNTHETIC_FWSC_SIZE, False


TEST_FWSC_DATA, TEST_FWSC_SIZE, TEST_FWSC_IS_REAL = _get_test_asset()


def _make_index_json(asset_size):
    return json.dumps({
        'version': 1,
        'updated': '2026-11-28T17:30:00Z',
        'builds': [
            {
                'id': 'felucca-1.8.4',
                'name': 'Felucca 1.8.4',
                'version': TAG,
                'channel': 'stable',
                'file': ASSET_PATH,
                'size': asset_size,
                'sha256': '',
                'created': '2026-11-28T17:30:00Z',
            },
            {
                'id': 'felucca-1.8.3',
                'name': 'Felucca 1.8.3',
                'version': 'v1.8.3',
                'channel': 'stable',
                'file': 'builds/dev/felucca-1.8.3.fwsc',
                'size': 980,
                'sha256': '',
                'created': '2026-11-27T12:00:00Z',
            },
        ],
    }).encode()


INDEX_JSON = _make_index_json(TEST_FWSC_SIZE)


class _Handler(BaseHTTPRequestHandler):
    def log_message(self, format, *args):
        pass  # silence request logging

    def do_GET(self):
        path = self.path.split('?')[0]

        if path == '/index.json':
            self.send_response(200)
            self.send_header('Content-Type', 'application/json')
            self.send_header('Content-Length', str(len(INDEX_JSON)))
            self.end_headers()
            self.wfile.write(INDEX_JSON)
        elif path == f'/{ASSET_PATH}':
            self.send_response(200)
            self.send_header('Content-Type', 'application/octet-stream')
            self.send_header('Content-Length', str(len(TEST_FWSC_DATA)))
            self.end_headers()
            self.wfile.write(TEST_FWSC_DATA)
        else:
            self.send_response(404)
            self.send_header('Content-Length', '0')
            self.end_headers()


class MockOtaProxy:
    def __init__(self, port=8099):
        self.port = port
        self._server = None
        self._thread = None

    def start(self):
        self._server = HTTPServer(('0.0.0.0', self.port), _Handler)
        self._thread = threading.Thread(target=self._server.serve_forever,
                                        daemon=True)
        self._thread.start()

    def stop(self):
        if self._server:
            self._server.shutdown()
            self._thread.join(timeout=5)
            self._server = None
            self._thread = None
