# SPDX-License-Identifier: GPL-3.0-only
"""Localhost HTTP to SysEx proxy: curl localhost:PORT/api/info drives a USB-connected FM-1."""
import argparse
import base64
import io
import json
import os
import struct
import sys
from http.server import BaseHTTPRequestHandler, HTTPServer

sys.path.insert(0, os.path.join(os.path.dirname(__file__), "."))
from modd_client import ModdClient, SysExTransport  # noqa: E402

client = None


class NotFound(Exception):
    pass


def to_int(s):
    try:
        return int(s, 0)
    except ValueError:
        raise NotFound(s)


def screenshot_raw():
    shot = client.t.request("screenshot")
    return shot["width"], shot["height"], shot["data"]


def rgb565_to_png(w, h, raw):
    from PIL import Image
    pixels = bytearray(w * h * 3)
    for i in range(0, len(raw), 2):
        v = struct.unpack('<H', raw[i:i + 2])[0]
        j = (i // 2) * 3
        pixels[j] = ((v >> 11) & 0x1F) << 3
        pixels[j + 1] = ((v >> 5) & 0x3F) << 2
        pixels[j + 2] = (v & 0x1F) << 3
    img = Image.frombytes('RGB', (w, h), bytes(pixels))
    buf = io.BytesIO()
    img.save(buf, format='PNG')
    return buf.getvalue()


def screenshot():
    w, h, data = screenshot_raw()
    return {"width": w, "height": h, "format": "rgb565",
            "data": base64.b64encode(data).decode("ascii")}


def route(path):
    p = [x for x in path.split("?")[0].split("/") if x]
    n = len(p)
    if p == ["api", "info"]:
        return client.info()
    if p == ["api", "page"]:
        return client.page()
    if n == 2 and p[0] == "modd":
        return client.page(p[1])
    if p == ["api", "track", "sel"]:
        return client.track()
    if p == ["api", "screenshot"]:
        return screenshot()
    if p == ["api", "screenshot.png"]:
        w, h, data = screenshot_raw()
        return ("png", rgb565_to_png(w, h, data))
    if n >= 3 and p[:2] == ["api", "input"]:
        kind = p[2]
        if kind == "button" and n == 6:
            return client.button(p[3], sub=p[4], value=to_int(p[5]))
        if kind == "enc" and n == 5:
            return client.encoder(p[3], to_int(p[4]))
        if kind == "key" and n == 5:
            return client.keys(to_int(p[3]), sub=p[4])
        if kind == "pot" and n == 5 and p[4] == "release":
            return client.pot()
        if kind == "pot" and n == 5:
            return client.pot(to_int(p[4]))
    if n == 3 and p[:2] == ["api", "param"]:
        return client.param(to_int(p[2]))
    if n == 6 and p[:2] == ["api", "param"] and p[3] == "set":
        return client.param(to_int(p[2]), value=int(p[5]))
    raise NotFound(path)


class Handler(BaseHTTPRequestHandler):
    def send_json(self, code, obj):
        body = json.dumps(obj).encode()
        self.send_response(code)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def send_binary(self, content_type, data):
        self.send_response(200)
        self.send_header("Content-Type", content_type)
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        self.wfile.write(data)

    def do_GET(self):
        try:
            result = route(self.path)
            if isinstance(result, tuple) and result[0] == "png":
                self.send_binary("image/png", result[1])
                return
            code = 200
        except NotFound:
            result, code = {"error": "not found"}, 404
        except Exception as e:
            result, code = {"error": f"device error: {e}"}, 502
        self.send_json(code, result)

    def log_message(self, fmt, *args):
        print(f"{self.address_string()} {fmt % args}")


def main():
    global client
    ap = argparse.ArgumentParser(description="HTTP to SysEx proxy for the modd FM-1")
    ap.add_argument("--port", type=int, default=8100)
    ap.add_argument("--midi-port", default=None)
    args = ap.parse_args()
    client = ModdClient(SysExTransport(port=args.midi_port))
    srv = HTTPServer(("127.0.0.1", args.port), Handler)
    print(f"modd proxy on http://127.0.0.1:{args.port}")
    try:
        srv.serve_forever()
    except KeyboardInterrupt:
        pass


if __name__ == "__main__":
    main()
