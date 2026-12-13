# SPDX-License-Identifier: GPL-3.0-only
"""Unit tests for tools/device/modd_client.py. No hardware needed."""
import os
import sys
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "tools", "device"))

from fm1_midi import pack7, unpack7  # noqa: E402
from hbdeploy import frame, parse  # noqa: E402
from modd_client import ModdClient, SysExTransport, HttpTransport  # noqa: E402,F401

CMDS = range(0x32, 0x39)


def _payload(n, seed):
    return bytes((seed * 31 + i * 7) & 0xFF for i in range(n))


class TestPack7RoundTrip(unittest.TestCase):
    def test_round_trip(self):
        for cmd in CMDS:
            for n in (0, 1, 6, 7, 8, 64, 255):
                data = _payload(n, cmd)
                packed = pack7(data)
                self.assertTrue(all(b < 0x80 for b in packed), hex(cmd))
                self.assertEqual(bytes(unpack7(packed))[:n], data, (hex(cmd), n))


class TestFrameParse(unittest.TestCase):
    def test_preserves_fields(self):
        for cmd in CMDS:
            for n in (0, 5, 256):
                payload = _payload(n, cmd)
                msg = frame(cmd, 3, payload)
                self.assertEqual(msg[0], 0xF0)
                self.assertEqual(msg[-1], 0xF7)
                got = parse(msg)
                self.assertIsNotNone(got, (hex(cmd), n))
                c, seq, p = got
                self.assertEqual(c & 0x3F, cmd & 0x3F)
                self.assertEqual(seq, 3)
                self.assertEqual(bytes(p), payload)


class TestCrcMismatch(unittest.TestCase):
    def test_corrupt_byte_rejected(self):
        msg = bytearray(frame(0x32, 1, b"hello world"))
        self.assertIsNotNone(parse(bytes(msg)))
        msg[-3] ^= 0x01  # inside the packed payload+CRC, stays 7-bit
        self.assertIsNone(parse(bytes(msg)))


class MockTransport:
    def __init__(self, responses):
        self.responses = responses
        self.calls = []

    def request(self, op, **kwargs):
        self.calls.append((op, kwargs))
        return self.responses.get(op, {})

    def close(self):
        pass


class TestModdClientMock(unittest.TestCase):
    def setUp(self):
        self.t = MockTransport({
            "info": {"firmware": "modd", "version": "1.0", "uptime_ms": 1234, "build_time": 0, "git_sha": "abc", "ip": 0, "page": "home", "engine": "fm6"},
            "page": {"page": "settings"},
            "track": {"track": 0, "engine_id": 2, "preset": 5, "engine": "fm6"},
            "param": {"id": 0, "value": 64, "name": "cutoff"},
            "input": {"status": "ok"},
        })
        self.c = ModdClient(self.t)

    def test_info(self):
        r = self.c.info()
        for k in ("version", "uptime_ms", "page", "engine"):
            self.assertIn(k, r)
        self.assertEqual(self.t.calls[-1][0], "info")

    def test_page(self):
        self.assertIn("page", self.c.page())
        self.assertEqual(self.t.calls[-1], ("page", {"name": None, "sub": None}))
        self.assertIn("page", self.c.page("settings"))
        self.assertEqual(self.t.calls[-1], ("page", {"name": "settings", "sub": None}))

    def test_track(self):
        r = self.c.track()
        for k in ("track", "engine_id", "preset", "engine"):
            self.assertIn(k, r)

    def test_param(self):
        r = self.c.param(0)
        for k in ("id", "value", "name"):
            self.assertIn(k, r)
        self.assertEqual(self.t.calls[-1], ("param", {"idx": 0, "value": None}))

    def test_input(self):
        r = self.c.input("button", name="play")
        self.assertIn("status", r)
        self.assertEqual(self.t.calls[-1], ("input", {"kind": "button", "name": "play"}))

    def test_helpers_route_to_input(self):
        self.c.encoder("presets", 2)
        self.assertEqual(self.t.calls[-1], ("input", {"kind": "enc", "name": "presets", "clicks": 2}))
        self.c.button("play")
        self.assertEqual(self.t.calls[-1][1]["kind"], "button")


if __name__ == "__main__":
    unittest.main()
