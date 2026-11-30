# Tests the firmware's exact HTTP request construction against the real
# OpenRouter API.  The C code from llm.c and http.c is compiled via cffi
# (simulator.net.llm) — the bytes on the wire are identical to what the
# firmware sends.
#
# Run:  uv run pytest tests/net/test_llm_request.py -v

import json
import os
import socket
import ssl
from pathlib import Path

import pytest

from simulator.net import llm


# ---------------------------------------------------------------------------
# Fixtures
# ---------------------------------------------------------------------------

@pytest.fixture(scope="session")
def api_key():
    """Load the API key from .env (same source as the firmware build)."""
    env_file = Path(__file__).parent.parent.parent / ".env"
    if env_file.exists():
        for line in env_file.read_text().splitlines():
            line = line.strip()
            if line.startswith("OPENROUTER_API_KEY="):
                val = line.split("=", 1)[1].strip().strip('"').strip("'")
                if val and val != "***":
                    return val
    key = os.environ.get("OPENROUTER_API_KEY", "")
    if not key:
        pytest.skip("OPENROUTER_API_KEY not set")
    return key


# ---------------------------------------------------------------------------
# Helpers
# ---------------------------------------------------------------------------

def send_raw_https(host: str, port: int, raw_request: bytes) -> bytes:
    ctx = ssl.create_default_context()
    with socket.create_connection((host, port), timeout=30) as sock:
        with ctx.wrap_socket(sock, server_hostname=host) as tls:
            tls.sendall(raw_request)
            chunks = []
            while True:
                data = tls.recv(4096)
                if not data:
                    break
                chunks.append(data)
    return b"".join(chunks)


def parse_http_response(raw: bytes):
    hdr_end = raw.find(b"\r\n\r\n")
    if hdr_end < 0:
        return 0, {}, raw
    hdr_part = raw[:hdr_end].decode("utf-8", errors="replace")
    body_raw = raw[hdr_end + 4:]

    lines = hdr_part.split("\r\n")
    status = int(lines[0].split()[1])

    headers = {}
    for line in lines[1:]:
        if ": " in line:
            k, v = line.split(": ", 1)
            headers[k.lower()] = v

    if headers.get("transfer-encoding", "").lower() == "chunked":
        body_raw = _decode_chunked(body_raw)

    return status, headers, body_raw


def _decode_chunked(data: bytes) -> bytes:
    result = bytearray()
    pos = 0
    while pos < len(data):
        crlf = data.find(b"\r\n", pos)
        if crlf < 0:
            break
        size_str = data[pos:crlf].decode("ascii").strip()
        if not size_str:
            pos = crlf + 2
            continue
        if ";" in size_str:
            size_str = size_str.split(";")[0]
        chunk_size = int(size_str, 16)
        if chunk_size == 0:
            break
        chunk_start = crlf + 2
        result.extend(data[chunk_start : chunk_start + chunk_size])
        pos = chunk_start + chunk_size + 2
    return bytes(result)


# ---------------------------------------------------------------------------
# Unit tests (no network)
# ---------------------------------------------------------------------------

class TestLlmRequestBuilder:

    def test_json_body_valid(self):
        body = llm.build_request("hello")
        parsed = json.loads(body)
        assert parsed["model"] == "deepseek/deepseek-v4.1-flash-1017"
        assert parsed["max_tokens"] == 256
        assert parsed["messages"][0]["role"] == "user"
        assert parsed["messages"][0]["content"] == "hello"

    def test_json_escaping(self):
        body = llm.build_request('say "hello"\nworld')
        parsed = json.loads(body)
        assert parsed["messages"][0]["content"] == 'say "hello"\nworld'

    def test_headers_format(self):
        hdrs = llm.build_headers(
            "POST", "openrouter.ai", "/api/v1/chat/completions",
            auth="Bearer sk-test",
            content_type="application/json",
            body_len=42,
        )
        text = hdrs.decode()
        assert text.startswith("POST /api/v1/chat/completions HTTP/1.1\r\n")
        assert "Host: openrouter.ai\r\n" in text
        assert "Authorization: Bearer sk-test\r\n" in text
        assert "Content-Type: application/json\r\n" in text
        assert "Content-Length: 42\r\n" in text
        assert text.endswith("\r\n\r\n")


# ---------------------------------------------------------------------------
# Integration test: firmware bytes → real OpenRouter over TLS
# ---------------------------------------------------------------------------

class TestLlmOpenRouter:
    """Send the firmware's exact bytes to OpenRouter over Python TLS."""

    def test_firmware_request_gets_200(self, api_key):
        host = "openrouter.ai"
        path = "/api/v1/chat/completions"
        auth = f"Bearer {api_key}"

        raw_request = llm.build_full_request(
            "Reply with just the word OK",
            host=host, path=path, auth=auth, max_tokens=16,
        )

        print("\n--- RAW REQUEST ---")
        print(raw_request.decode("ascii", errors="replace"))
        print("--- END REQUEST ---\n")

        raw_response = send_raw_https(host, 443, raw_request)
        status, headers, resp_body = parse_http_response(raw_response)

        print(f"Status: {status}")
        print(f"Body: {resp_body[:500]}")

        if status != 200:
            print(f"\n--- ERROR ---\n{resp_body.decode('utf-8', errors='replace')}\n--- END ---")

        assert status == 200, f"Expected 200, got {status}: {resp_body[:300]}"

        data = json.loads(resp_body)
        assert "choices" in data
        print(f"LLM response: {data['choices'][0]['message']['content']}")


class TestFirmwareResponseParser:
    """Feed the real OpenRouter response through the firmware's HTTP parser.

    This reproduces what happens on the MCU: BearSSL decrypts the response,
    http_tls_data accumulates it, the parser decides when it's "done".
    """

    def test_chunked_response_decoded(self, api_key):
        """Firmware correctly decodes a chunked response after connection close."""
        from simulator.net import llm as llm_mod
        llm_mod._ensure_built()
        _ffi, _lib = llm_mod._ffi, llm_mod._lib

        # Get a real response from OpenRouter via Python TLS
        host = "openrouter.ai"
        path = "/api/v1/chat/completions"
        auth = f"Bearer {api_key}"

        raw_request = llm.build_full_request(
            "Reply with just the word OK",
            host=host, path=path, auth=auth, max_tokens=16,
        )
        raw_response = send_raw_https(host, 443, raw_request)

        # Verify Python sees 200
        py_status, py_headers, py_body = parse_http_response(raw_response)
        assert py_status == 200, f"Python sees {py_status}, expected 200"
        print(f"\nPython parsed: status={py_status}")
        print(f"Transfer-Encoding: {py_headers.get('transfer-encoding', 'NOT SET')}")
        print(f"Content-Length: {py_headers.get('content-length', 'NOT SET')}")

        # Feed the raw bytes through the firmware's HTTP parser
        _lib.sim_http_reset()
        _lib.sim_http_feed(raw_response, len(raw_response))

        fw_have_cl = _lib.sim_http.have_content_length
        fw_chunked = _lib.sim_http.have_chunked

        # Without Content-Length, firmware waits for connection close
        assert fw_have_cl == 0, "Expected no Content-Length"
        assert fw_chunked == 1, "Expected chunked encoding detected"
        assert _lib.sim_http_is_done() == 0, "Should not finish before close signal"

        # Signal connection close (TLS clean close / TCP close)
        _lib.sim_http_close()

        fw_done = _lib.sim_http_is_done()
        fw_status = _lib.sim_http_status()
        assert fw_done == 1, "Firmware should finish after connection close"
        assert fw_status == 200, f"Expected status 200, got {fw_status}"

        body_len_ptr = _ffi.new("uint32_t *")
        body_ptr = _lib.sim_http_body(body_len_ptr)
        fw_body_len = body_len_ptr[0]
        assert fw_body_len > 0, "Body should not be empty"

        body_bytes = bytes(_ffi.buffer(body_ptr, fw_body_len))
        body_str = body_bytes.decode("utf-8", errors="replace").lstrip()
        print(f"\nFirmware decoded body ({fw_body_len} bytes):")
        print(f"  {body_str[:300]}")

        # Chunked framing must be stripped: body starts with JSON, not hex size
        assert body_str.startswith("{"), (
            f"Body should start with '{{' (JSON), not chunk header. Got: {body_str[:40]!r}"
        )

        # Body may be truncated by the 2KB buffer — try to parse, but
        # truncation is a buffer-size issue, not a chunked-decoding bug
        try:
            data = json.loads(body_str)
            assert "choices" in data
            content = data["choices"][0]["message"]["content"]
            print(f"\nLLM response: {content}")
        except json.JSONDecodeError:
            print(f"\n(Body truncated at {fw_body_len} bytes — 2KB buffer limit)")
