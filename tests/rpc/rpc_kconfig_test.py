#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Dmitry Kireev (@DimmKirr)
"""Unit tests for RPC Kconfig integration."""
import subprocess
import sys
from pathlib import Path

import pytest
from kconfiglib import Kconfig, BOOL, expr_str

ROOT = Path(__file__).resolve().parents[2]
KCONFIG = ROOT / 'Kconfig'


@pytest.fixture(autouse=True)
def skip_if_no_kconfig():
    if not KCONFIG.exists():
        pytest.skip('Kconfig not yet created')


@pytest.fixture
def kconf():
    return Kconfig(str(KCONFIG), warn=False)


def test_rpc_kconfig_parses(kconf):
    rpc = kconf.syms['RPC']
    assert rpc.type == BOOL


def test_rpc_depends_on_lwip(kconf):
    """RPC needs the IP stack, whichever link carries it (WiFi or USB)."""
    rpc = kconf.syms['RPC']
    dep = expr_str(rpc.direct_dep)
    assert 'LWIP' in dep, f'RPC must depend on LWIP, got: {dep}'
    assert 'WIFI' not in dep.replace('WIFI_LWIP', ''), \
        f'RPC must not depend on the WiFi radio, got: {dep}'


def test_rpc_port_default(kconf):
    port = kconf.syms['RPC_PORT']
    assert port is not None
    # RPC depends on the IP stack only: enable it directly, not through one link's options
    # (WIFI gained a SYS_MENU dependency on 2026-11-20, which left RPC off here).
    kconf.syms['LWIP'].set_value(2)  # y
    kconf.syms['RPC'].set_value(2)
    assert str(port.str_value) == '80'


def test_dev_defconfig_includes_rpc():
    genconfig = ROOT / 'tools' / 'build' / 'genconfig.py'
    if not genconfig.exists():
        pytest.skip('tools/genconfig.py not found')
    import tempfile
    with tempfile.TemporaryDirectory() as tmpdir:
        r = subprocess.run(
            [sys.executable, str(genconfig), '--defconfig', 'modd_core_emu', '--outdir', tmpdir],
            capture_output=True, text=True, cwd=str(ROOT))
        assert r.returncode == 0, r.stderr
        header = Path(tmpdir) / 'config.h'
        text = header.read_text()
        assert '#define CONFIG_RPC 1' in text
        assert '#define CONFIG_RPC_PORT 9222' in text
