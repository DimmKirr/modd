# SPDX-License-Identifier: GPL-3.0-only
"""Localhost HTTP to SysEx proxy: curl localhost:PORT/api/info drives a USB-connected FM-1."""
import argparse
import base64
import io
import json
import os
import struct
import subprocess
import sys
import tempfile
import threading
import time
import urllib.parse
from http.server import BaseHTTPRequestHandler, HTTPServer

sys.path.insert(0, os.path.join(os.path.dirname(__file__), "."))
from modd_client import ModdClient, SysExTransport, HttpTransport  # noqa: E402

client = None
_flash_lock = threading.Lock()
_transport_args = {}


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
    import zlib
    pixels = bytearray(w * h * 3)
    for i in range(0, len(raw), 2):
        v = struct.unpack('<H', raw[i:i + 2])[0]
        j = (i // 2) * 3
        pixels[j] = ((v >> 11) & 0x1F) << 3
        pixels[j + 1] = ((v >> 5) & 0x3F) << 2
        pixels[j + 2] = (v & 0x1F) << 3
    # Minimal PNG: no Pillow dependency
    def _png_chunk(tag, data):
        c = tag + data
        return struct.pack('>I', len(data)) + c + struct.pack('>I', zlib.crc32(c) & 0xFFFFFFFF)
    scanlines = bytearray()
    stride = w * 3
    for y in range(h):
        scanlines.append(0)  # filter: None
        scanlines.extend(pixels[y * stride:(y + 1) * stride])
    return (b'\x89PNG\r\n\x1a\n'
            + _png_chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 2, 0, 0, 0))
            + _png_chunk(b'IDAT', zlib.compress(bytes(scanlines)))
            + _png_chunk(b'IEND', b''))


def screenshot():
    w, h, data = screenshot_raw()
    return {"width": w, "height": h, "format": "rgb565",
            "data": base64.b64encode(data).decode("ascii")}


def route(path):
    parsed = urllib.parse.urlparse(path)
    p = [x for x in parsed.path.split("/") if x]
    qs = urllib.parse.parse_qs(parsed.query)
    n = len(p)

    # --- info ---
    if p == ["api", "info"] or p == ["json", "version"]:
        return client.info()

    # --- pages index ---
    if p == ["api", "pages"]:
        return client.pages()

    # --- page navigation ---
    # D_PAGE sets dbg_page_target; D_PAGE_DATA reads it.
    # Always call page() before page_data() so the target is current.
    if p == ["api", "page"]:
        pg = client.page()
        d = client.page_data()
        d["modal"] = pg.get("modal", False)
        return d
    if n == 2 and p[0] == "modd":
        r = client.page(p[1])
        d = client.page_data()
        d["ok"] = r.get("ok", True)
        return d
    if n == 3 and p[0] == "modd":
        r = client.page(p[1], sub=p[2])
        d = client.page_data()
        d["ok"] = r.get("ok", True)
        d["sub"] = p[2]
        return d

    # --- page set (FX page slot) ---
    if n == 5 and p[:2] == ["api", "page"] and p[2] == "set":
        return client.page_set(to_int(p[3]), to_int(p[4]))

    # --- track ---
    if p == ["api", "track", "sel"]:
        return client.track()
    if n == 3 and p[:2] == ["api", "track"] and p[2] != "sel":
        return client.track_ext(to_int(p[2]))
    if n == 5 and p[:2] == ["api", "track"] and p[3] == "engine":
        return client.track_ext(to_int(p[2]), engine=to_int(p[4]))

    # --- screenshot ---
    if p == ["api", "screenshot"]:
        return screenshot()
    if p == ["api", "screenshot.png"]:
        w, h, data = screenshot_raw()
        return ("png", rgb565_to_png(w, h, data))

    # --- input ---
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

    # --- param ---
    if n == 3 and p[:2] == ["api", "param"]:
        return client.param_page(to_int(p[2]))
    if n == 6 and p[:2] == ["api", "param"] and p[3] == "set":
        return client.param(to_int(p[2]), value=int(p[5]))
    if n == 6 and p[:2] == ["api", "param"] and p[3] == "turn":
        return client.param_turn(to_int(p[2]), to_int(p[4]), to_int(p[5]))

    # --- fx ---
    if p == ["api", "fx", "slot"]:
        return client.fx()
    if p == ["api", "fx", "off"]:
        return client.fx(subcmd=1)
    if n == 5 and p[:2] == ["api", "fx"] and p[2] == "on":
        return client.fx(subcmd=2, type=to_int(p[3]), amount=to_int(p[4]))
    if n == 6 and p[:2] == ["api", "fx"] and p[2] == "unit":
        return client.fx(subcmd=3, unit=to_int(p[3]), type=to_int(p[4]), amount=to_int(p[5]))

    # --- led ---
    if n == 4 and p[:2] == ["api", "led"] and p[2] == "test":
        return client.led(subcmd=0, id=to_int(p[3]))
    if n == 4 and p[:2] == ["api", "led"] and p[2] == "fill":
        return client.led(subcmd=1, id=to_int(p[3]))

    # --- log ---
    if p == ["api", "log"]:
        return client.log_text()

    # --- llm ---
    if p == ["api", "llm"]:
        return client.llm()
    if p == ["api", "llm", "generate"]:
        prompt = qs.get("prompt", ["hello"])[0]
        return client.llm_gen(prompt)

    # --- not available over SysEx ---
    if p == ["api", "audio", "capture"] or (n >= 2 and p[:2] == ["api", "mem"]):
        return ("unsupported", {"error": "not available over SysEx"})
    if p == ["openapi.json"]:
        return ("unsupported", {"error": "not available over SysEx"})

    raise NotFound(path)


def do_flash(fwsc_data, force=False):
    """Flash a .fwsc package via fm1_install.py.

    Closes the proxy's MIDI transport so the installer can open the port,
    then reopens it.  Returns (exit_code, output_text).
    """
    global client
    if not _flash_lock.acquire(blocking=False):
        return -1, "flash already in progress"

    try:
        with tempfile.NamedTemporaryFile(suffix=".fwsc", delete=False) as f:
            f.write(fwsc_data)
            pkg_path = f.name

        # Release the MIDI port so the installer can claim it
        old_transport = client.t
        if hasattr(old_transport, "p"):
            p = old_transport.p
            if p.out:
                p.out.close_port()
            if p.inp:
                p.inp.close_port()

        try:
            script = os.path.join(os.path.dirname(__file__), "fm1_install.py")
            cmd = [sys.executable, script, pkg_path, "--yes"]
            if force:
                cmd.append("--no-loader-check")
            midi_port = _transport_args.get("midi_port")
            if midi_port:
                cmd.extend(["--port", midi_port])

            result = subprocess.run(cmd, capture_output=True, text=True, timeout=300)
            output = result.stdout + result.stderr
            return result.returncode, output.strip()
        finally:
            os.unlink(pkg_path)
            # Reopen the MIDI transport with retries (FM-1 reboots after flash)
            midi_port = _transport_args.get("midi_port")
            for attempt in range(15):
                try:
                    new_transport = SysExTransport(port=midi_port)
                    client = ModdClient(new_transport)
                    print(f"MIDI reconnected (attempt {attempt + 1})")
                    break
                except Exception as e:
                    if attempt < 14:
                        time.sleep(2)
                    else:
                        print(f"warning: could not reopen MIDI after flash: {e}")
    finally:
        _flash_lock.release()


def _reconnect_transport():
    """Try to reconnect the MIDI transport (e.g. after USB host mode switch)."""
    global client
    midi_port = _transport_args.get("midi_port")
    for attempt in range(5):
        try:
            new_transport = SysExTransport(port=midi_port)
            client = ModdClient(new_transport)
            print(f"MIDI reconnected (attempt {attempt + 1})")
            return True
        except Exception:
            if attempt < 4:
                time.sleep(1)
    return False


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
            if isinstance(result, tuple) and result[0] == "unsupported":
                result, code = result[1], 501
            else:
                code = 200
        except NotFound:
            result, code = {"error": "not found"}, 404
        except SystemExit as e:
            if _reconnect_transport():
                try:
                    result = route(self.path)
                    if isinstance(result, tuple) and result[0] == "png":
                        self.send_binary("image/png", result[1])
                        return
                    code = 200
                except Exception:
                    result, code = {"error": f"device timeout (reconnect ok, retry failed): {e}"}, 504
            else:
                result, code = {"error": f"device timeout: {e}"}, 504
        except Exception as e:
            result, code = {"error": f"device error: {e}"}, 502
        self.send_json(code, result)

    def do_POST(self):
        try:
            parsed = urllib.parse.urlparse(self.path)
            p = [x for x in parsed.path.split("/") if x]
            qs = urllib.parse.parse_qs(parsed.query)

            if p == ["api", "flash"]:
                length = int(self.headers.get("Content-Length", 0))
                if length == 0:
                    self.send_json(400, {"error": "empty body; POST the .fwsc file contents"})
                    return
                body = self.rfile.read(length)
                force = qs.get("force", ["0"])[0] in ("1", "true")
                print(f"flash: received {len(body)} bytes, force={force}")
                code, output = do_flash(body, force=force)
                if code == -1:
                    self.send_json(409, {"error": output})
                elif code == 0:
                    self.send_json(200, {"ok": True, "output": output})
                else:
                    self.send_json(502, {"ok": False, "exit_code": code, "output": output})
            else:
                self.send_json(404, {"error": "not found"})
        except Exception as e:
            self.send_json(500, {"error": str(e)})

    def log_message(self, fmt, *args):
        print(f"{self.address_string()} {fmt % args}")


def main():
    global client
    ap = argparse.ArgumentParser(description="HTTP to SysEx proxy for the modd FM-1")
    ap.add_argument("--port", type=int, default=8100)
    ap.add_argument("--midi-port", default=None)
    ap.add_argument("--http", default=None, metavar="URL",
                    help="use HTTP transport to a running emulator instead of SysEx "
                         "(e.g. --http http://localhost:8080)")
    args = ap.parse_args()
    if args.http:
        transport = HttpTransport(args.http)
        label = f"HTTP→{args.http}"
    else:
        transport = SysExTransport(port=args.midi_port)
        label = "SysEx"
        _transport_args["midi_port"] = args.midi_port
    client = ModdClient(transport)
    srv = HTTPServer(("127.0.0.1", args.port), Handler)
    print(f"modd proxy on http://127.0.0.1:{args.port} ({label})")
    try:
        srv.serve_forever()
    except KeyboardInterrupt:
        pass


if __name__ == "__main__":
    main()
