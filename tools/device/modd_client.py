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
D_PAGES, D_TRACK_EXT, D_FX, D_LED = 0x39, 0x3A, 0x3B, 0x3C
D_PAGE_SET, D_PARAM_TURN = 0x3D, 0x3E
D_PAGE_DATA, D_PARAM_PAGE = 0x2B, 0x2C
D_LOG_TEXT, D_LLM, D_LLM_GEN = 0x24, 0x25, 0x26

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
        at = 1
        firmware, at = _cstr(r, at)
        version, at = _cstr(r, at)
        uptime = struct.unpack_from("<I", r, at)[0]; at += 4
        build_time = struct.unpack_from("<I", r, at)[0]; at += 4
        git_sha, at = _cstr(r, at)
        ip = struct.unpack_from("<I", r, at)[0]; at += 4
        page, at = _cstr(r, at)
        engine, at = _cstr(r, at)
        d = {"firmware": firmware, "version": version, "uptime_ms": uptime,
             "build_time": build_time, "git_sha": git_sha, "ip": ip,
             "page": page, "engine": engine}
        if at + 20 <= len(r):
            d["init_info"] = struct.unpack_from("<I", r, at)[0]; at += 4
            d["init_detail"] = struct.unpack_from("<I", r, at)[0]; at += 4
            d["init_dn"] = struct.unpack_from("<I", r, at)[0]; at += 4
            d["init_up"] = struct.unpack_from("<I", r, at)[0]; at += 4
            d["init_idle"] = struct.unpack_from("<I", r, at)[0]; at += 4
        if at < len(r) and r[at] == 1:
            at += 1
            if at + 24 <= len(r):
                d["diag_ld"] = struct.unpack_from("<I", r, at)[0]; at += 4
                d["diag_detail"] = struct.unpack_from("<I", r, at)[0]; at += 4
                d["diag_decision"] = struct.unpack_from("<I", r, at)[0]; at += 4
                d["diag_dn"] = struct.unpack_from("<I", r, at)[0]; at += 4
                d["diag_up"] = struct.unpack_from("<I", r, at)[0]; at += 4
                d["diag_idle"] = struct.unpack_from("<I", r, at)[0]; at += 4
        elif at < len(r):
            at += 1
        if at + 4 <= len(r):
            d["ota_staged"] = struct.unpack_from("<I", r, at)[0]; at += 4
        if at < len(r) and r[at] == 1:
            at += 1
            if at + 32 <= len(r):
                d["crash_pc"] = struct.unpack_from("<I", r, at)[0]; at += 4
                d["crash_ra"] = struct.unpack_from("<I", r, at)[0]; at += 4
                d["crash_sp"] = struct.unpack_from("<I", r, at)[0]; at += 4
                d["crash_vec"] = struct.unpack_from("<I", r, at)[0]; at += 4
                d["crash_dbg"] = struct.unpack_from("<I", r, at)[0]; at += 4
                d["crash_ms"] = struct.unpack_from("<I", r, at)[0]; at += 4
                d["crash_count"] = struct.unpack_from("<I", r, at)[0]; at += 4
                d["crash_emu"] = struct.unpack_from("<I", r, at)[0]; at += 4
        return d

    def _op_page(self, name=None, sub=None):
        if name is None:
            payload = b"\0"
        else:
            payload = name.encode() + b"\0"
            if sub:
                payload += sub.encode() + b"\0"
        r = _check(self._ask(D_PAGE, payload), "page")
        page_name, at = _cstr(r, 1)
        d = {"ok": True, "page": page_name}
        if at + 2 <= len(r):
            d["index"] = r[at]
            d["modal"] = bool(r[at + 1])
        return d

    def _chunked_json(self, cmd, prefix=b""):
        buf = bytearray()
        while True:
            off_bytes = struct.pack("<I", len(buf))
            r = _check(self._ask(cmd, prefix + off_bytes), cmd)
            total = struct.unpack_from("<I", r, 1)[0]
            chunk = r[5:]
            if not chunk:
                break
            buf += chunk
            if len(buf) >= total:
                break
        return json.loads(buf[:total].decode("utf-8", "replace"))

    def _op_page_data(self):
        return self._chunked_json(D_PAGE_DATA)

    def _op_param_page(self, idx):
        return self._chunked_json(D_PARAM_PAGE, bytes([idx]))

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

    def _op_pages(self):
        pages = []
        cur = 0
        npage = 0
        start = 0
        while True:
            r = _check(self._ask(D_PAGES, bytes([start])), "pages")
            cur, npage, end = r[1], r[2], r[3]
            at = 4
            while len(pages) < end and at < len(r):
                name, at = _cstr(r, at)
                title, at = _cstr(r, at)
                view = r[at] if at < len(r) else 0
                at += 1
                pages.append({"index": len(pages), "name": name, "title": title, "view": view})
            if end >= npage:
                break
            start = end
        return {"current": cur, "count": npage, "pages": pages}

    def _op_track_ext(self, track=None, engine=None):
        k = 0xFF if track is None else track
        if engine is not None:
            payload = bytes([k, 1, engine])
        else:
            payload = bytes([k])
        r = _check(self._ask(D_TRACK_EXT, payload), "track_ext")
        return {"track": r[1], "engine_id": r[2], "preset": r[3],
                "selected": bool(r[4]), "engine": _cstr(r, 5)[0]}

    def _op_fx(self, subcmd=0, type=0, amount=0, unit=0):
        if subcmd == 1:
            payload = bytes([1])
        elif subcmd == 2:
            payload = bytes([2, type, amount])
        elif subcmd == 3:
            payload = bytes([3, unit, type, amount])
        else:
            payload = bytes([0])
        r = _check(self._ask(D_FX, payload), "fx")
        return {"state": r[1], "type": r[2], "amount": r[3],
                "bytes": struct.unpack_from("<I", r, 4)[0],
                "unit": _cstr(r, 8)[0]}

    def _op_led(self, subcmd=0, id=-1):
        _check(self._ask(D_LED, bytes([subcmd, id & 0xFF])), "led")
        return {"ok": True}

    def _op_page_set(self, slot, value):
        payload = struct.pack("<Bh", slot, value)
        r = _check(self._ask(D_PAGE_SET, payload), "page_set")
        return {"slot": r[1], "value": struct.unpack_from("<h", r, 2)[0]}

    def _op_param_turn(self, idx, slot, steps):
        payload = struct.pack("<BBh", idx, slot, steps)
        r = _check(self._ask(D_PARAM_TURN, payload), "param_turn")
        return {"index": r[1], "slot": r[2], "value": struct.unpack_from("<h", r, 3)[0]}

    def _op_log_text(self):
        r = _check(self._ask(D_LOG_TEXT), "log_text")
        total = struct.unpack_from("<I", r, 1)[0]
        count = struct.unpack_from("<I", r, 5)[0]
        lines = []
        at = 9
        for _ in range(count):
            if at >= len(r):
                break
            line, at = _cstr(r, at)
            lines.append(line)
        return {"count": total, "entries": lines}

    def _op_llm(self):
        r = _check(self._ask(D_LLM), "llm")
        text, _ = _cstr(r, 6)
        d = {"busy": r[1], "valid": r[2], "error": r[3],
             "state": r[4], "http_busy": r[5]}
        if r[2] and text:
            d["text"] = text
        return d

    def _op_llm_gen(self, prompt="hello"):
        r = self._ask(D_LLM_GEN, prompt.encode() + b"\0")
        return {"rc": 0 if r and r[0] == 0 else 1}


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

    def _op_page(self, name=None, sub=None):
        if name is None:
            return self._get("/api/page")
        path = "/modd/" + name
        if sub:
            path += "/" + sub
        return self._get(path)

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

    def _op_pages(self):
        return self._get("/api/pages")

    def _op_track_ext(self, track=None, engine=None):
        if track is None:
            return self._get("/api/track/sel")
        if engine is not None:
            return self._get(f"/api/track/{track}/engine/{engine}")
        return self._get(f"/api/track/{track}")

    def _op_fx(self, subcmd=0, type=0, amount=0, unit=0):
        if subcmd == 1:
            return self._get("/api/fx/off")
        if subcmd == 2:
            return self._get(f"/api/fx/on/{type}/{amount}")
        if subcmd == 3:
            return self._get(f"/api/fx/unit/{unit}/{type}/{amount}")
        return self._get("/api/fx/slot")

    def _op_led(self, subcmd=0, id=-1):
        if subcmd == 1:
            return self._get(f"/api/led/fill/{id}")
        return self._get(f"/api/led/test/{id}")

    def _op_page_set(self, slot, value):
        return self._get(f"/api/page/set/{slot}/{value}")

    def _op_param_turn(self, idx, slot, steps):
        return self._get(f"/api/param/{idx}/turn/{slot}/{steps}")

    def _op_log_text(self):
        return self._get("/api/log")

    def _op_llm(self):
        return self._get("/api/llm")

    def _op_llm_gen(self, prompt="hello"):
        return self._get("/api/llm/generate?" + urllib.parse.urlencode({"prompt": prompt}))

    def _op_page_data(self):
        return self._get("/api/page")

    def _op_param_page(self, idx):
        return self._get(f"/api/param/{idx}")


class ModdClient:
    def __init__(self, transport=None, *, http=None, midi=None):
        if transport is None:
            transport = HttpTransport(http) if http else SysExTransport(midi)
        self.t = transport

    def info(self):
        return self.t.request("info")

    def page(self, name=None, sub=None):
        return self.t.request("page", name=name, sub=sub)

    def pages(self):
        return self.t.request("pages")

    def page_data(self):
        return self.t.request("page_data")

    def param_page(self, idx):
        return self.t.request("param_page", idx=idx)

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

    def track_ext(self, track=None, engine=None):
        return self.t.request("track_ext", track=track, engine=engine)

    def fx(self, subcmd=0, **kw):
        return self.t.request("fx", subcmd=subcmd, **kw)

    def led(self, subcmd=0, id=-1):
        return self.t.request("led", subcmd=subcmd, id=id)

    def page_set(self, slot, value):
        return self.t.request("page_set", slot=slot, value=value)

    def param_turn(self, idx, slot, steps):
        return self.t.request("param_turn", idx=idx, slot=slot, steps=steps)

    def log_text(self):
        return self.t.request("log_text")

    def llm(self):
        return self.t.request("llm")

    def llm_gen(self, prompt="hello"):
        return self.t.request("llm_gen", prompt=prompt)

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
