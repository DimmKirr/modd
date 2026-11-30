# simulator.net.tls — firmware's BearSSL TLS client compiled for the host.
#
# Runs the exact C code from firmware/src/net/tls.c + BearSSL, with lwIP
# replaced by buffers.  Python does the TCP transport; the C does the crypto
# and state machine — same code path as the MCU.
#
# Usage:
#   from simulator.net.tls import TlsSession
#   sess = TlsSession("openrouter.ai")
#   # loop: send sess.get_output() to socket, feed socket data via sess.feed()
#   # until sess.is_ready(), then sess.write(http_request), read sess.read()

from __future__ import annotations

import importlib.util
import socket
import subprocess
import sys
from pathlib import Path

_ffi = None
_lib = None


def _ensure_built():
    global _ffi, _lib
    if _lib is not None:
        return

    net_dir = Path(__file__).parent
    build_script = net_dir / "_tls_build.py"

    subprocess.check_call(
        [sys.executable, str(build_script)],
        cwd=str(net_dir),
    )

    so_files = list(net_dir.glob("_tls_cffi*.so"))
    if not so_files:
        so_files = list(net_dir.glob("_tls_cffi*.pyd"))
    if not so_files:
        raise ImportError("_tls_cffi .so not found after build")

    spec = importlib.util.spec_from_file_location("_tls_cffi", str(so_files[0]))
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    _ffi = mod.ffi
    _lib = mod.lib


class TlsSession:
    """Drives the firmware's BearSSL TLS engine over a plain TCP socket.

    Python owns the TCP socket; the C code does TLS exactly as the firmware.
    """

    IDLE = 0
    HANDSHAKE = 1
    READY = 2
    ERROR = 3

    def __init__(self, host: str, port: int = 443):
        _ensure_built()
        self._host = host
        self._port = port
        self._sock: socket.socket | None = None

    def connect_and_handshake(self, timeout: float = 15.0) -> None:
        """Open TCP, run BearSSL handshake, return when READY."""
        self._sock = socket.create_connection(
            (self._host, self._port), timeout=timeout,
        )
        self._sock.setblocking(False)

        rc = _lib.sim_tls_start(self._host.encode())
        if rc != 0:
            raise RuntimeError("sim_tls_start failed")

        # pump: send ClientHello, receive ServerHello, etc.
        import select
        deadline = __import__("time").time() + timeout
        while not _lib.sim_tls_is_ready():
            if __import__("time").time() > deadline:
                raise TimeoutError("TLS handshake timed out")
            if _lib.sim_tls_state() == self.ERROR:
                raise RuntimeError("TLS handshake error")

            self._flush_output()
            self._read_input(deadline)
            _lib.sim_tls_poll()

    def write(self, data: bytes) -> int:
        """Encrypt and send application data."""
        n = _lib.sim_tls_write(data, len(data))
        self._flush_output()
        return n

    def read_response(self, timeout: float = 30.0) -> bytes:
        """Read until the server closes the connection."""
        import time
        deadline = time.time() + timeout
        chunks: list[bytes] = []
        prev_state = _lib.sim_tls_state()

        while True:
            if time.time() > deadline:
                break

            self._read_input(deadline)
            _lib.sim_tls_poll()
            self._flush_output()

            out = _ffi.new("uint8_t[65536]")
            n = _lib.sim_tls_read(out, 65536)
            if n > 0:
                chunks.append(bytes(_ffi.buffer(out, n)))

            state = _lib.sim_tls_state()
            if state == self.IDLE or state == self.ERROR:
                break
            # BearSSL clean close: state stays READY but engine is CLOSED
            # — no more data will come
            if state == prev_state and n == 0 and _lib.sim_tls_output_pending() == 0:
                # check if socket has closed
                import select
                ready, _, _ = select.select([self._sock], [], [], 0.01)
                if ready:
                    try:
                        peek = self._sock.recv(1, socket.MSG_PEEK)
                        if not peek:
                            break  # server closed TCP
                    except (BlockingIOError, ConnectionResetError, OSError):
                        break

        return b"".join(chunks)

    def close(self):
        _lib.sim_tls_close()
        if self._sock:
            self._sock.close()
            self._sock = None

    def _flush_output(self):
        """Send any pending encrypted bytes from BearSSL to the socket."""
        pending = _lib.sim_tls_output_pending()
        if pending == 0:
            return
        buf = _ffi.new(f"uint8_t[{pending}]")
        n = _lib.sim_tls_get_output(buf, pending)
        if n > 0 and self._sock:
            self._sock.sendall(bytes(_ffi.buffer(buf, n)))

    def _read_input(self, deadline: float):
        """Read available bytes from socket and feed to BearSSL."""
        import select
        import time
        remaining = max(0.01, deadline - time.time())
        ready, _, _ = select.select([self._sock], [], [], min(remaining, 0.5))
        if ready:
            try:
                data = self._sock.recv(16384)
                if data:
                    _lib.sim_tls_feed(data, len(data))
                elif len(data) == 0:
                    pass  # connection closed
            except (BlockingIOError, ConnectionResetError):
                pass
