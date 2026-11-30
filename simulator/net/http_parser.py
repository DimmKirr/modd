# simulator.net.http — firmware's HTTP response parser compiled for the host.
#
# These are the exact C functions from firmware/src/net/http.c that parse
# status lines, find the header/body boundary, and extract Content-Length.

from __future__ import annotations

from simulator.net.llm import _ensure_built, _ffi, _lib


def _get():
    global _ffi, _lib
    # llm module already built the cffi lib; re-import its globals
    from simulator.net import llm
    llm._ensure_built()
    return llm._ffi, llm._lib


def parse_status(data: bytes) -> int:
    """Parse HTTP status code from raw response header bytes.

    Returns the 3-digit status code, or -1 on parse failure.
    Exact firmware logic from http_parse_status().
    """
    ffi, lib = _get()
    return lib.http_parse_status(data, len(data))


def find_body(data: bytes) -> int:
    """Find the \\r\\n\\r\\n header terminator in raw HTTP response bytes.

    Returns the byte offset where the body starts (after the blank line),
    or 0 if the terminator is not found yet. Exact firmware logic.
    """
    ffi, lib = _get()
    return lib.http_find_body(data, len(data))


def parse_content_length(headers: bytes) -> tuple[int, bool]:
    """Parse Content-Length from raw HTTP headers.

    Returns (value, found). Exact firmware logic — case-insensitive
    scan for 'Content-Length:' then digit parse.
    """
    ffi, lib = _get()
    found = ffi.new("uint8_t *")
    val = lib.http_parse_content_length(headers, len(headers), found)
    return val, bool(found[0])
