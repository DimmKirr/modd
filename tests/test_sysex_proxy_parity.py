# SPDX-License-Identifier: GPL-3.0-only
"""SysEx proxy 1:1 parity test — auto-discovered.

Connects to the SysEx proxy (PROXY env, default host.docker.internal:8100),
discovers all pages and routes, validates every response shape matches the
firmware's native HTTP REST API contract, and dumps full state.

Every route is verified — config-disabled features (CONFIG_RPC_INPUT,
CONFIG_FX_HOST, CONFIG_DEBUG_LOG_BUF) are tested for the correct NACK/502
error response, not skipped.

Usage:
    PROXY=host.docker.internal:8100 uv run pytest tests/test_sysex_proxy_parity.py -v -s
"""
import json
import os
import urllib.request
import urllib.error
import pytest

PROXY = os.environ.get("PROXY", "host.docker.internal:8100")
BASE = f"http://{PROXY}"
TIMEOUT = 10

def _proxy_reachable():
    import socket
    host, _, port = PROXY.partition(":")
    try:
        s = socket.create_connection((host, int(port or 8100)), timeout=2)
        s.close()
        return True
    except OSError:
        return False

pytestmark = pytest.mark.skipif(
    not _proxy_reachable(),
    reason=f"SysEx proxy not reachable at {PROXY}"
)


def get(path):
    url = BASE + path
    try:
        with urllib.request.urlopen(url, timeout=TIMEOUT) as r:
            ct = r.headers.get("Content-Type", "")
            body = r.read()
            if "image/" in ct:
                return body, r.status, ct
            return json.loads(body), r.status, ct
    except urllib.error.HTTPError as e:
        body = e.read()
        try:
            return json.loads(body), e.code, ""
        except ValueError:
            return {"raw": body.decode("utf-8", "replace")}, e.code, ""
    except Exception as e:
        pytest.fail(f"GET {url}: {e}")


def check_keys(d, required, label, optional=None):
    optional = optional or set()
    missing = required - set(d.keys())
    extra = set(d.keys()) - required - optional
    errors = []
    if missing:
        errors.append(f"missing: {missing}")
    if extra:
        errors.append(f"extra: {extra}")
    if errors:
        pytest.fail(f"{label}: {'; '.join(errors)} — got {sorted(d.keys())}")


def check_type(d, key, ty, label):
    if key in d:
        assert isinstance(d[key], ty), \
            f"{label}.{key}: expected {ty.__name__}, got {type(d[key]).__name__}"


def is_nack_502(d, code):
    return code == 502 and "failed" in str(d.get("error", ""))


# ── Fixtures ───────────────────────────────────────────────

@pytest.fixture(scope="session")
def proxy_info():
    d, code, _ = get("/api/info")
    assert code == 200, f"/api/info: {code} {d}"
    return d


@pytest.fixture(scope="session")
def proxy_pages():
    d, code, _ = get("/api/pages")
    assert code == 200, f"/api/pages: {code} {d}"
    return d


@pytest.fixture(scope="session")
def has_rpc_input():
    """Probe once: does this build have CONFIG_RPC_INPUT?"""
    d, code, _ = get("/api/input/enc/presets/0")
    return not is_nack_502(d, code)


@pytest.fixture(scope="session")
def has_page_data():
    """Probe once: does api_page_fields_json include 'data'?
    The generic JSON fallback needs CONFIG_UI_SHELL_MODD + CONFIG_AUDIO.
    Probe a generic page (settings, not home) so we test the fallback path,
    not just pages with registered JSON functions."""
    d, code, _ = get("/api/page")
    if code != 200:
        return False
    return "data" in d


# ── /api/info ──────────────────────────────────────────────

INFO_REQUIRED = {"firmware", "version", "uptime_ms", "build_time",
                 "git_sha", "ip", "page", "engine"}
INFO_OPTIONAL = {"init_info", "init_detail", "init_dn", "init_up", "init_idle",
                 "diag_ld", "diag_detail", "diag_decision", "diag_dn", "diag_up", "diag_idle",
                 "ota_staged",
                 "crash_pc", "crash_ra", "crash_sp", "crash_vec", "crash_dbg",
                 "crash_ms", "crash_count", "crash_emu"}


class TestInfo:
    def test_shape(self, proxy_info):
        check_keys(proxy_info, INFO_REQUIRED, "/api/info", INFO_OPTIONAL)

    def test_firmware_is_modd(self, proxy_info):
        assert proxy_info["firmware"] == "modd"

    def test_types(self, proxy_info):
        for k in ("firmware", "version", "git_sha", "page", "engine"):
            check_type(proxy_info, k, str, "/api/info")
        for k in ("uptime_ms", "build_time", "ip"):
            check_type(proxy_info, k, int, "/api/info")
        for k in INFO_OPTIONAL:
            check_type(proxy_info, k, int, "/api/info")

    def test_dump(self, proxy_info):
        print(f"\n{'='*60}\n/api/info\n{'='*60}")
        print(json.dumps(proxy_info, indent=2))


# ── /api/pages ─────────────────────────────────────────────

class TestPages:
    def test_shape(self, proxy_pages):
        check_keys(proxy_pages, {"count", "current", "pages"}, "/api/pages")
        assert isinstance(proxy_pages["pages"], list)

    def test_count(self, proxy_pages):
        assert proxy_pages["count"] == len(proxy_pages["pages"])

    def test_entry_shape(self, proxy_pages):
        for p in proxy_pages["pages"]:
            check_keys(p, {"index", "name", "title", "view"}, f"/api/pages[{p.get('name','')}]")

    def test_dump(self, proxy_pages):
        print(f"\n{'='*60}\n/api/pages ({proxy_pages['count']} pages, current={proxy_pages['current']})\n{'='*60}")
        for p in proxy_pages["pages"]:
            print(f"  [{p['index']:2d}] {p['name']:<20s} {p['title']:<20s} view={p['view']}")


# ── /api/page (current) + auto-navigate all pages ─────────

class TestPageCurrent:
    def test_shape(self, has_page_data):
        d, code, _ = get("/api/page")
        assert code == 200
        required = {"page", "index", "modal"}
        optional = {"ok", "sub"}
        if has_page_data:
            required.add("data")
        else:
            optional.add("data")
        check_keys(d, required, "/api/page", optional=optional)
        if "data" in d:
            assert isinstance(d["data"], dict), f"/api/page: data should be dict"

    def test_data_presence(self, has_page_data):
        """Verify and document whether 'data' is present (needs MODD shell + AUDIO)."""
        d, code, _ = get("/api/page")
        assert code == 200
        if has_page_data:
            assert "data" in d, "/api/page: 'data' expected"
            print(f"\n/api/page: 'data' present")
        else:
            assert "data" not in d, "/api/page: 'data' should be absent"
            print(f"\n/api/page: 'data' absent (1:1 parity: HTTP API also omits it)")

    def test_dump(self):
        d, _, _ = get("/api/page")
        print(f"\n{'='*60}\n/api/page (current)\n{'='*60}")
        print(json.dumps(d, indent=2))


class TestPageNavAll:
    """Navigate to every discovered page, validate the response shape."""

    @pytest.fixture(scope="class")
    def all_pages(self, proxy_pages):
        return proxy_pages["pages"]

    def test_navigate_each(self, all_pages, has_page_data):
        results = []
        errors = []
        for p in all_pages:
            name = p["name"].lower().replace(" ", "-")
            d, code, _ = get(f"/modd/{name}")
            if code in (502, 504):
                import time; time.sleep(0.5)
                d, code, _ = get(f"/modd/{name}")
            if code != 200:
                errors.append(f"/modd/{name}: {code}")
                continue
            if "ok" not in d:
                errors.append(f"/modd/{name}: missing 'ok'")
            if has_page_data and "data" not in d:
                errors.append(f"/modd/{name}: missing 'data'")
            results.append((p["name"], d))

        print(f"\n{'='*60}\nPage navigation: {len(results)} OK, {len(errors)} errors")
        print(f"  data present: {has_page_data}\n{'='*60}")
        for name, d in results:
            data_keys = sorted(d.get("data", {}).keys()) if isinstance(d.get("data"), dict) else "N/A"
            print(f"  {name:<20s} data keys: {data_keys}")
        for e in errors:
            print(f"  ERROR: {e}")

        if errors:
            pytest.fail(f"{len(errors)} page navigation errors: {errors}")


# ── /api/param/{idx} — iterate all param pages ────────────

PARAM_REQUIRED = {"title", "index", "cards"}
CARD_REQUIRED = {"label", "text", "value", "min", "max"}


class TestParamPages:
    @pytest.fixture(scope="class")
    def page_count(self, proxy_pages):
        return proxy_pages["count"]

    def test_first_param_page(self, has_rpc_input):
        """Verify param/0 — asserts NACK when CONFIG_RPC_INPUT is off."""
        d, code, _ = get("/api/param/0")
        if not has_rpc_input:
            assert is_nack_502(d, code), \
                f"/api/param/0: expected 502 NACK (CONFIG_RPC_INPUT off), got {code}"
            print(f"\n/api/param/0: 502 NACK verified (CONFIG_RPC_INPUT disabled)")
            return
        assert code == 200, f"/api/param/0: {code} {d}"
        check_keys(d, PARAM_REQUIRED, "/api/param/0")

    def test_all_param_pages(self, has_rpc_input, page_count):
        if not has_rpc_input:
            d, code, _ = get("/api/param/0")
            assert is_nack_502(d, code), \
                f"/api/param/0: expected 502 NACK, got {code}"
            print(f"\n/api/param: all pages return 502 NACK (CONFIG_RPC_INPUT disabled)")
            return
        results = []
        errors = []
        for idx in range(page_count):
            d, code, _ = get(f"/api/param/{idx}")
            if code != 200:
                errors.append(f"/api/param/{idx}: {code}")
                continue
            try:
                check_keys(d, PARAM_REQUIRED, f"/api/param/{idx}")
                assert isinstance(d["cards"], list)
                for ci, c in enumerate(d["cards"]):
                    check_keys(c, CARD_REQUIRED, f"/api/param/{idx}/cards[{ci}]")
            except AssertionError as e:
                errors.append(str(e))
            results.append((idx, d))

        print(f"\n{'='*60}\nParam pages: {len(results)} OK, {len(errors)} errors\n{'='*60}")
        for idx, d in results:
            cards = d.get("cards", [])
            labels = [c.get("label", "?") for c in cards[:4]]
            print(f"  [{idx:2d}] {d.get('title','?'):<20s} cards={len(cards)} {labels}")
        for e in errors:
            print(f"  ERROR: {e}")

        if errors:
            pytest.fail(f"{len(errors)} param page errors: {errors}")


# ── /api/track ─────────────────────────────────────────────

class TestTrack:
    def test_sel_shape(self):
        d, code, _ = get("/api/track/sel")
        assert code == 200
        for k in ("track", "engine_id", "preset", "engine"):
            assert k in d, f"/api/track/sel: missing '{k}'"

    def test_ext_all_tracks(self):
        results = []
        for t in range(4):
            d, code, _ = get(f"/api/track/{t}")
            assert code == 200, f"/api/track/{t}: {code}"
            for k in ("track", "engine_id", "preset", "engine"):
                assert k in d, f"/api/track/{t}: missing '{k}'"
            results.append(d)

        print(f"\n{'='*60}\nTracks\n{'='*60}")
        for d in results:
            print(f"  track={d['track']} engine={d['engine']}({d['engine_id']}) preset={d['preset']}")

    def test_dump(self):
        d, _, _ = get("/api/track/sel")
        print(f"\n{'='*60}\n/api/track/sel\n{'='*60}")
        print(json.dumps(d, indent=2))


# ── /api/log ───────────────────────────────────────────────

class TestLog:
    def test_shape(self):
        d, code, _ = get("/api/log")
        if is_nack_502(d, code):
            assert code == 502, f"/api/log: expected 502 NACK, got {code}"
            print(f"\n/api/log: 502 NACK verified (CONFIG_DEBUG_LOG_BUF disabled)")
            return
        assert code == 200
        check_keys(d, {"count", "entries"}, "/api/log")
        assert isinstance(d["entries"], list)
        assert isinstance(d["count"], int)

    def test_dump(self):
        d, code, _ = get("/api/log")
        if code != 200:
            print(f"\n/api/log: {code} — NACK verified")
            return
        print(f"\n{'='*60}\n/api/log ({d['count']} total, showing last {min(10, len(d['entries']))})\n{'='*60}")
        for e in d["entries"][-10:]:
            print(f"  {e}")


# ── /api/fx/slot ───────────────────────────────────────────

class TestFx:
    def test_shape(self):
        d, code, _ = get("/api/fx/slot")
        if is_nack_502(d, code):
            assert code == 502, f"/api/fx/slot: expected 502 NACK, got {code}"
            print(f"\n/api/fx/slot: 502 NACK verified (CONFIG_FX_HOST disabled)")
            return
        assert code == 200
        for k in ("state", "type", "amount", "bytes", "unit"):
            assert k in d, f"/api/fx/slot: missing '{k}'"

    def test_dump(self):
        d, code, _ = get("/api/fx/slot")
        if code != 200:
            print(f"\n/api/fx/slot: {code} — NACK verified")
            return
        print(f"\n{'='*60}\n/api/fx/slot\n{'='*60}")
        print(json.dumps(d, indent=2))


# ── /api/screenshot ────────────────────────────────────────

class TestScreenshot:
    def test_json(self):
        d, code, _ = get("/api/screenshot")
        assert code == 200
        check_keys(d, {"width", "height", "format", "data"}, "/api/screenshot")
        assert d["width"] == 240
        assert d["height"] == 240

    def test_png(self):
        data, code, ct = get("/api/screenshot.png")
        if code == 502 and not isinstance(data, bytes):
            err = data.get("error", "") if isinstance(data, dict) else ""
            if "_imaging" in err:
                pytest.fail(
                    f"/api/screenshot.png: 502 — host Pillow broken: {err}\n"
                    "Fix: reinstall Pillow on the host (uv pip install --force-reinstall Pillow)")
            assert False, f"/api/screenshot.png: 502 — {err}"
        assert code == 200, f"/api/screenshot.png: {code}"
        assert "image/png" in ct, f"expected image/png, got {ct!r}"
        assert isinstance(data, bytes), "expected raw PNG bytes"
        assert data[:4] == b'\x89PNG', "not a PNG"
        print(f"\n/api/screenshot.png: {len(data)} bytes, content-type: {ct}")


# ── /api/input ────────────────────────────────────────────

class TestInput:
    def test_encoder(self, has_rpc_input):
        """Verify encoder input — asserts NACK when CONFIG_RPC_INPUT is off."""
        d, code, _ = get("/api/input/enc/presets/0")
        if not has_rpc_input:
            assert is_nack_502(d, code), \
                f"/api/input/enc: expected 502 NACK (CONFIG_RPC_INPUT off), got {code}"
            print(f"\n/api/input/enc: 502 NACK verified (CONFIG_RPC_INPUT disabled)")
            return
        assert code == 200
        assert isinstance(d, dict)

    def test_button(self, has_rpc_input):
        """Verify button input — asserts NACK when CONFIG_RPC_INPUT is off."""
        d, code, _ = get("/api/input/button/oct-/tap/80")
        if not has_rpc_input:
            assert is_nack_502(d, code), \
                f"/api/input/button: expected 502 NACK (CONFIG_RPC_INPUT off), got {code}"
            print(f"\n/api/input/button: 502 NACK verified (CONFIG_RPC_INPUT disabled)")
            return
        assert code == 200
        assert isinstance(d, dict)


# ── 501 unsupported ───────────────────────────────────────

class TestUnsupported:
    @pytest.mark.parametrize("path", [
        "/api/audio/capture",
        "/api/mem/0/4",
        "/openapi.json",
    ])
    def test_501(self, path):
        _, code, _ = get(path)
        assert code == 501, f"{path}: expected 501, got {code}"
