# SPDX-License-Identifier: GPL-3.0-only
"""Python SDK for the modd firmware: SysEx over USB-MIDI or the HTTP REST API."""
import base64
import json
import os
import struct
import sys
import urllib.parse
import urllib.request

sys.path.insert(0, os.path.join(os.path.dirname(__file__), "."))
import hbdeploy
import fm1_midi  # noqa: F401  (port discovery lives here; Port uses it)

D_PAGE, D_INPUT, D_PARAM, D_TRACK, D_INFO, D_LCD_META, D_LCD = 0x32, 0x33, 0x34, 0x35, 0x36, 0x37, 0x38

BUTTONS = ["oct-", "oct+", "fx", "scl", "env", "lfo", "edit", "glo", "home", "save", "arp", "seq", "play", "rec"]
ENCODERS = ["select", "algorithm", "knob1", "knob2", "knob3", "knob4", "presets"]
SUBS = {0: "tap", 1: "down", 2: "up"}
SUB_IDS = {v: k for k, v in SUBS.items()}
IN_BUTTON, IN_ENCODER, IN_KEYS, IN_POT = 1, 2, 3, 4


class ModdError(RuntimeError):
    pass


def _index(names, v, what):
    if isinstance(v, int):
        return v
    try:
        return names.index(v)
    except ValueError:
        raise ModdError(f"unknown {what} {v!r}; one of {', '.join(names)}")


def _sub(v):
    return v if isinstance(v, int) else SUB_IDS[v]


def _cstr(b, at=0):
    end = b.find(b"\0", at)
    if end < 0:
        end = len(b)
    return b[at:end].decode("utf-8", "replace"), end + 1


def _check(r, what):
    if not r or r[0] != 0:
        raise ModdError(f"{what} failed (status {r[0] if r else 'none'})")
    return r


class Transport:
    def request(self, op, **kw):
        raise NotImplementedError

    def close(self):
        pass


class SysExTransport(Transport):
    def __init__(self, port=None, timeout=1.0):
        self.p = port if isinstance(port, hbdeploy.Port) else hbdeploy.Port(port)
        self.timeout = timeout

    def _ask(self, cmd, payload=b""):
        return self.p.ask(cmd, payload, timeout=self.timeout)

    def request(self, op, **kw):
        return getattr(self, "_op_" + op)(**kw)

    def _op_info(self):
        r = _check(self._ask(D_INFO), "info")
        version, at = _cstr(r, 1)
        uptime = struct.unpack_from("<I", r, at)[0]
        page, at = _cstr(r, at + 4)
        engine, _ = _cstr(r, at)
        return {"version": version, "uptime_ms": uptime, "page": page, "engine": engine}

    def _op_page(self, name=None):
        payload = b"\0" if name is None else name.encode() + b"\0"
        r = _check(self._ask(D_PAGE, payload), "page")
        return {"page": _cstr(r, 1)[0]}

    def _op_input(self, kind, **kw):
        if kind == "button":
            body = (IN_BUTTON, _sub(kw.get("sub", "tap")), _index(BUTTONS, kw["name"], "button"), kw.get("value", 0))
        elif kind == "enc":
            body = (IN_ENCODER, 0, _index(ENCODERS, kw["name"], "encoder"), kw["clicks"])
        elif kind == "keys":
            body = (IN_KEYS, _sub(kw.get("sub", "tap")), 0, kw["mask"])
        elif kind == "pot":
            v = kw.get("value")
            body = (IN_POT, 1, 0, -1) if v is None else (IN_POT, 0, 0, v)
        else:
            raise ModdError(f"unknown input kind {kind!r}")
        t, sub, i, v = body
        fmt = "<BBBh" if t == IN_ENCODER or (t == IN_POT and v < 0) else "<BBBH"
        _check(self._ask(D_INPUT, struct.pack(fmt, t, sub, i, v)), "input")
        return {"ok": True}

    def _op_param(self, idx, value=None):
        payload = bytes([idx, 0]) if value is None else struct.pack("<BBH", idx, 1, value & 0xFFFF)
        r = _check(self._ask(D_PARAM, payload), "param")
        name, _ = _cstr(r, 4)
        return {"id": r[1], "value": struct.unpack_from("<H", r, 2)[0], "name": name}

    def _op_track(self):
        r = _check(self._ask(D_TRACK), "track")
        return {"track": r[1], "engine_id": r[2], "preset": r[3], "engine": _cstr(r, 4)[0]}

    def _op_screenshot(self):
        m = _check(self._ask(D_LCD_META), "lcd meta")
        w, h, fmt, size = struct.unpack_from("<HHBI", m, 1)
        data = bytearray()
        while len(data) < size:
            r = _check(self._ask(D_LCD, struct.pack("<I", len(data))), "lcd")
            if len(r) <= 1:
                raise ModdError("lcd read returned no data")
            data += r[1:]
        return {"width": w, "height": h, "format": fmt, "data": bytes(data[:size])}


class HttpTransport(Transport):
    def __init__(self, base="http://localhost:8080", timeout=5.0):
        self.base = base.rstrip("/")
        self.timeout = timeout

    def _get(self, path):
        url = self.base + urllib.parse.quote(path, safe="/-_.:")
        try:
            with urllib.request.urlopen(url, timeout=self.timeout) as r:
                body = r.read()
        except OSError as e:
            raise ModdError(f"GET {url}: {e}")
        try:
            return json.loads(body)
        except ValueError:
            return {"text": body.decode("utf-8", "replace")}

    def request(self, op, **kw):
        return getattr(self, "_op_" + op)(**kw)

    def _op_info(self):
        return self._get("/api/info")

    def _op_page(self, name=None):
        return self._get("/api/page" if name is None else "/modd/" + name)

    def _op_input(self, kind, **kw):
        if kind == "button":
            name = BUTTONS[kw["name"]] if isinstance(kw["name"], int) else kw["name"]
            sub = kw.get("sub", "tap")
            sub = SUBS[sub] if isinstance(sub, int) else sub
            ms = kw.get("value", 80) or 80
            return self._get(f"/api/input/button/{name}/{sub}/{ms}")
        if kind == "enc":
            name = ENCODERS[kw["name"]] if isinstance(kw["name"], int) else kw["name"]
            return self._get(f"/api/input/enc/{name}/{kw['clicks']}")
        if kind == "keys":
            sub = kw.get("sub", "tap")
            sub = SUBS[sub] if isinstance(sub, int) else sub
            return self._get(f"/api/input/key/{kw['mask']}/{sub}")
        if kind == "pot":
            v = kw.get("value")
            return self._get("/api/input/pot/master/release" if v is None else f"/api/input/pot/master/{v}")
        raise ModdError(f"unknown input kind {kind!r}")

    def _op_param(self, idx, value=None):
        return self._get(f"/api/param/{idx}" if value is None else f"/api/param/{idx}/set/0/{value}")

    def _op_track(self):
        return self._get("/api/track/sel")

    def _op_screenshot(self):
        r = self._get("/api/screenshot")
        if "data" not in r:
            raise ModdError("screenshot reply has no data")
        r["data"] = base64.b64decode(r["data"])
        r.setdefault("width", r.get("w"))
        r.setdefault("height", r.get("h"))
        return r


class ModdClient:
    def __init__(self, transport=None, *, http=None, midi=None):
        if transport is None:
            transport = HttpTransport(http) if http else SysExTransport(midi)
        self.t = transport

    def info(self):
        return self.t.request("info")

    def page(self, name=None):
        return self.t.request("page", name=name)

    def input(self, kind, **kw):
        return self.t.request("input", kind=kind, **kw)

    def button(self, name, sub="tap", value=80):
        return self.input("button", name=name, sub=sub, value=value)

    def encoder(self, name, clicks):
        return self.input("enc", name=name, clicks=clicks)

    def keys(self, mask, sub="tap"):
        return self.input("keys", mask=mask, sub=sub)

    def pot(self, value=None):
        return self.input("pot", value=value)

    def param(self, idx, value=None):
        return self.t.request("param", idx=idx, value=value)

    def track(self):
        return self.t.request("track")

    def screenshot(self):
        try:
            import numpy as np
            from PIL import Image
        except ImportError:
            raise ModdError("screenshot() needs numpy and Pillow")
        r = self.t.request("screenshot")
        w, h = r["width"], r["height"]
        pixels = np.frombuffer(r["data"][:w * h * 2], dtype="<u2")
        red = ((pixels >> 11) & 0x1F) << 3
        green = ((pixels >> 5) & 0x3F) << 2
        blue = (pixels & 0x1F) << 3
        rgb = np.stack([red, green, blue], axis=-1).reshape(h, w, 3).astype(np.uint8)
        return Image.fromarray(rgb)

    def close(self):
        self.t.close()


if __name__ == "__main__":
    import argparse

    ap = argparse.ArgumentParser(description="query a modd FM-1 over SysEx or HTTP")
    ap.add_argument("--http", help="REST base URL, e.g. http://localhost:8080 (default: USB-MIDI)")
    ap.add_argument("--midi", help="part of the MIDI port name")
    ap.add_argument("--shot", help="save a screenshot to this PNG")
    a = ap.parse_args()
    c = ModdClient(http=a.http, midi=a.midi)
    print(json.dumps(c.info(), indent=2))
    if a.shot:
        c.screenshot().save(a.shot)
