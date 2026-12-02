# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Dmitry Kireev (@DimmKirr)
"""tools/ram_top.py: rank .data/.bss input sections from the linker map, so `task flash`
shows what fills the 96 KB RAM region before flashing."""
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools' / 'debug'))
import ram_top  # noqa: E402

MAP = """
.text           0x0000000002001000     0x1000
 .text.foo      0x0000000002001000       0x10 build/modd.o

.bss            0x0000000001c08040    0x17fa4 load address 0x000000000203c524
 .bss.wifi_tx_buf
                0x0000000001c08040     0x658 build/modd.o
 .bss.small     0x0000000001c08698       0x4 build/modd.o
 .bss.zero      0x0000000001c0869c       0x0 build/modd.o
 .bss.sched_stacks
                0x0000000001c0869c    0x2000 build/modd.o

.data           0x0000000001c1ffe4      0x100
 .data.table    0x0000000001c1ffe4      0x80 build/usb_sdk.o

.pool           0x0000000001c20000    0x140a8
 .pool          0x0000000001c20000    0x1000 build/modd.o
"""


def test_parse_ranks_data_and_bss_sections_only():
    rows = ram_top.parse(MAP)
    assert [r.name for r in rows] == ['.bss.sched_stacks', '.bss.wifi_tx_buf', '.data.table', '.bss.small']
    assert rows[0].size == 0x2000 and rows[0].section == 'bss' and rows[0].obj == 'modd.o'
    assert all(r.size > 0 for r in rows), 'zero-size sections dropped'
    assert not any(r.name.startswith('.pool') or r.name.startswith('.text') for r in rows)


def test_table_lists_top_n_with_total():
    out = ram_top.table(ram_top.parse(MAP), top=2)
    lines = out.splitlines()
    assert lines[0].startswith('.data+.bss:')
    assert '8192' in lines[0] + lines[1] + lines[2]
    assert 'sched_stacks' in lines[1] and 'wifi_tx_buf' in lines[2]
    assert len(lines) == 3


LLD_MAP = """     VMA      LMA     Size Align Out     In      Symbol
 2001000  2001000     1000     4 .text
 1c08040  2041040    17fa4    32 .bss
 1c08040  1c08040      658     4         /x/build/modd_core-open/modd.o:(.bss.wifi_tx_buf)
 1c08040  1c08040      658     1                 wifi_tx_buf
 1c08698  1c08698        4     4         /x/build/modd_core-open/modd.o:(.bss.small)
 1c0869c  1c0869c        0     4         /x/build/modd_core-open/modd.o:(.bss.zero)
 1c0869c  1c0869c     2000     4         /x/build/modd_core-open/modd.o:(.bss.sched_stacks)
 1c1ffe4  206d3b4      100     4 .data
 1c1ffe4  206d3b4       80     4         /x/build/modd_core-open/usb_sdk.o:(.data.table)
 1c20000  1c20000    140a8     4 .pool
 1c20000  1c20000     1000     4         /x/build/modd_core-open/modd.o:(.pool)
"""


def test_parse_reads_an_lld_map_like_a_gnu_one():
    rows = ram_top.parse(LLD_MAP)
    assert [r.name for r in rows] == ['.bss.sched_stacks', '.bss.wifi_tx_buf', '.data.table', '.bss.small']
    assert rows[0].size == 0x2000 and rows[0].section == 'bss' and rows[0].obj == 'modd.o'
    assert rows[2].obj == 'usb_sdk.o'
