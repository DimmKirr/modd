# simulator.net.llm — Python interface to the firmware's LLM request builder.
#
# The first import compiles the C code (cached as _llm_cffi.so).
# All functions return Python bytes, identical to what the firmware sends.

from __future__ import annotations

import importlib
import importlib.util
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
    build_script = net_dir / "_llm_build.py"

    # compile the .so into simulator/net/
    subprocess.check_call(
        [sys.executable, str(build_script)],
        cwd=str(net_dir),
    )

    # find the compiled .so and load it directly
    so_files = list(net_dir.glob("_llm_cffi*.so"))
    if not so_files:
        so_files = list(net_dir.glob("_llm_cffi*.pyd"))
    if not so_files:
        raise ImportError("cffi compile produced no .so — check _llm_build.py")

    spec = importlib.util.spec_from_file_location("_llm_cffi", str(so_files[0]))
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    _ffi = mod.ffi
    _lib = mod.lib


def build_request(prompt: str, max_tokens: int = 256) -> bytes:
    """Build the JSON body for an OpenRouter chat completion request.

    Returns the exact bytes the firmware would send as the POST body.
    """
    _ensure_built()
    rc = _lib.llm_build_request(prompt.encode("utf-8"), max_tokens)
    if rc != 0:
        raise ValueError("llm_build_request failed (buffer overflow?)")
    return bytes(_ffi.buffer(_lib.llm_req_buf, _lib.llm_req_len))


def build_headers(
    method: str,
    host: str,
    path: str,
    *,
    auth: str | None = None,
    content_type: str | None = None,
    body_len: int = 0,
) -> bytes:
    """Build HTTP request headers the way firmware/src/net/http.c does.

    Returns raw header bytes including the trailing \\r\\n\\r\\n.
    """
    _ensure_built()
    out = _ffi.new("char[512]")
    rlen = _lib.http_build_headers(
        method.encode(),
        host.encode(),
        path.encode(),
        auth.encode() if auth else _ffi.NULL,
        content_type.encode() if content_type else _ffi.NULL,
        body_len,
        out,
        512,
    )
    return bytes(_ffi.buffer(out, rlen))


def build_full_request(
    prompt: str,
    host: str = "openrouter.ai",
    path: str = "/api/v1/chat/completions",
    auth: str | None = None,
    max_tokens: int = 256,
) -> bytes:
    """Build the complete HTTP request (headers + body) as the firmware sends it."""
    body = build_request(prompt, max_tokens)
    hdrs = build_headers(
        "POST", host, path,
        auth=auth,
        content_type="application/json",
        body_len=len(body),
    )
    return hdrs + body
