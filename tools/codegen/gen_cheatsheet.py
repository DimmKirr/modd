#!/usr/bin/env python3
#  SPDX-License-Identifier: GPL-3.0-only
#  Copyright (C) 2026 Dmitry Kireev (@DimmKirr)
"""Generate a single-page controls cheatsheet (HTML + PDF) for a modd UI shell.

Teenage Engineering-inspired: device diagram + dense control table, one page.

    docs/ui/shells/<shell>/cheatsheet.html
    docs/ui/shells/<shell>/cheatsheet.pdf   (Playwright / headless Chromium)

Usage:
    python tools/codegen/gen_cheatsheet.py                  # HTML + PDF
    python tools/codegen/gen_cheatsheet.py --html-only      # HTML only
    python tools/codegen/gen_cheatsheet.py --shell modd --defconfig modd_core_emu
"""

from __future__ import annotations

import argparse
import html
import sys
from datetime import date
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

from gen_ui_map import (  # noqa: E402
    ROOT,
    load_defconfig,
    parse_page_details,
    parse_page_controls,
    parse_hw_controls,
    load_nav_map,
    BTN_DESC,
    ENC_DESC,
    _guards_met,
)


def esc(s: object) -> str:
    return html.escape(str(s), quote=True)


def view_label(view: str) -> str:
    return view.removeprefix("VIEW_").replace("_", " ").lower() if view else "home"


CSS = r"""
@page { margin: 0; }
* { box-sizing: border-box; margin: 0; padding: 0; }
body {
  background: #111; color: #ccc;
  font-family: ui-monospace, SFMono-Regular, "SF Mono", Menlo, Consolas, monospace;
  font-size: 12px; line-height: 1.35;
  width: 1600px; padding: 24px 32px 16px;
}

/* header */
.hdr { display: flex; justify-content: space-between; align-items: baseline;
  border-bottom: 1px solid #333; padding-bottom: 8px; margin-bottom: 16px; }
.hdr h1 { font-size: 18px; font-weight: 700; color: #fff; letter-spacing: 2px;
  text-transform: lowercase; }
.hdr .sub { color: #666; font-size: 11px; }

/* two-band layout: device + table side by side */
.bands { display: grid; grid-template-columns: 440px 1fr; gap: 28px;
  align-items: start; }

/* device diagram */
.device { position: relative; width: 420px; height: 340px;
  background: #1a1a1a; border: 1px solid #333; border-radius: 6px; }
.device .enc { position: absolute; width: 32px; height: 32px;
  border: 2px solid #555; border-radius: 50%; display: flex;
  align-items: center; justify-content: center;
  font-size: 8px; color: #999; font-weight: 600; }
.device .enc.active { border-color: #f90; color: #f90; }
.device .btn { position: absolute; height: 20px;
  border: 1px solid #444; border-radius: 3px; display: flex;
  align-items: center; justify-content: center;
  font-size: 8px; color: #888; font-weight: 500; background: #222; }
.device .btn.nav { background: #1a1a1a; border-color: #f90; color: #f90; }
.device .lcd { position: absolute; border: 1px solid #444;
  background: #0a0a1a; display: flex; align-items: center;
  justify-content: center; font-size: 9px; color: #444; }
.device .pot { position: absolute; width: 24px; height: 24px;
  border: 2px solid #444; border-radius: 50%;
  font-size: 7px; color: #666; display: flex;
  align-items: center; justify-content: center; }
.device .label { position: absolute; font-size: 8px; color: #555;
  white-space: nowrap; }
.device .keys { position: absolute; height: 28px; background: #222;
  border: 1px solid #333; border-radius: 2px; display: flex;
  align-items: center; justify-content: center;
  font-size: 8px; color: #555; }

/* control table */
.ctl-table { width: 100%; }
.ctl-table table { width: 100%; border-collapse: collapse; }
.ctl-table th { text-align: left; color: #666; font-weight: 600;
  font-size: 10px; text-transform: uppercase; letter-spacing: 1px;
  padding: 3px 6px; border-bottom: 1px solid #333; }
.ctl-table td { padding: 2px 6px; border-bottom: 1px solid #1a1a1a;
  font-size: 11px; vertical-align: top; white-space: nowrap; }
.ctl-table tr.view-row td { padding-top: 8px; border-bottom: 1px solid #333; }
.ctl-table .page-cell { color: #fff; font-weight: 500; }
.ctl-table .knob-val { color: #ccc; }
.ctl-table .empty { color: #333; }
.ctl-table .btn-tags { color: #777; font-size: 10px; }
.ctl-table tr:last-child td { border-bottom: none; }
.pill { display: inline-block; background: #2a1a00; border: 1px solid #f90;
  color: #f90; font-size: 9px; font-weight: 700; padding: 1px 5px;
  border-radius: 3px; text-transform: uppercase; letter-spacing: .5px;
  vertical-align: middle; }
.pill.hold { border-color: #c70; color: #c70; background: #1a1200; }
.pill.sm { font-size: 8px; padding: 1px 3px; }
.chev { color: #555; font-size: 10px; padding: 0 2px; }

/* footer */
.ftr { margin-top: 12px; color: #444; font-size: 10px; text-align: center; }

/* page 2: hierarchy */
.page-break { page-break-before: always; padding-top: 24px; }
.p2-hdr { display: flex; justify-content: space-between; align-items: baseline;
  border-bottom: 1px solid #333; padding-bottom: 8px; margin-bottom: 20px; }
.p2-hdr h2 { font-size: 18px; font-weight: 700; color: #fff; letter-spacing: 2px;
  text-transform: lowercase; }
.p2-hdr .sub { color: #666; font-size: 11px; }

.tree-cols { display: grid; grid-template-columns: 1fr 1fr; gap: 32px; }
.tree-col { }

.tree-row { display: flex; align-items: flex-start; margin-bottom: 14px; }
.tree-btn { width: 64px; flex-shrink: 0; padding-top: 2px; }
.tree-chev { width: 20px; flex-shrink: 0; color: #555; font-size: 13px;
  padding-top: 2px; text-align: center; }
.tree-pages { flex: 1; display: flex; flex-direction: column; gap: 2px; }
.tree-page { display: flex; align-items: baseline; gap: 8px; }
.tree-page .tp { font-size: 12px; color: #fff; font-weight: 500; }
.tree-page .tp-knobs { font-size: 10px; color: #555; }
.tree-page-sep { color: #444; font-size: 10px; padding: 0 1px; }
.tree-sel { font-size: 9px; color: #555; letter-spacing: .5px;
  text-transform: uppercase; margin-top: 2px; }

.global-box { margin-top: 24px; }
.global-box h3 { font-size: 13px; color: #666; text-transform: uppercase;
  letter-spacing: 1.5px; margin-bottom: 8px; font-weight: 600; }
.global-grid { display: grid; grid-template-columns: repeat(4, 1fr); gap: 8px; }
.global-item { background: #1a1a1a; border: 1px solid #262626; border-radius: 4px;
  padding: 8px 10px; }
.global-item .gi-name { font-size: 11px; color: #f90; font-weight: 600;
  text-transform: lowercase; }
.global-item .gi-desc { font-size: 10px; color: #666; margin-top: 2px; }

/* print: invert to light */
@media print {
  body { background: #fff; color: #222; }
  .device { background: #f8f8f8; border-color: #ccc; }
  .device .enc { border-color: #999; color: #666; }
  .device .enc.active { border-color: #c60; color: #c60; }
  .device .btn { background: #eee; border-color: #bbb; color: #555; }
  .device .btn.nav { background: #fff4e6; border-color: #c60; color: #c60; }
  .device .lcd { background: #eef; border-color: #bbb; color: #aaa; }
  .device .pot { border-color: #bbb; color: #888; }
  .device .label { color: #999; }
  .device .keys { background: #eee; border-color: #ccc; color: #999; }
  .ctl-table td { border-bottom-color: #eee; }
  .ctl-table tr.view-row td { border-bottom-color: #ccc; }
  .ctl-table .page-cell { color: #111; }
  .ctl-table .knob-val { color: #333; }
  .ctl-table .empty { color: #ccc; }
  .ctl-table .btn-tags { color: #888; }
  .ctl-table th { color: #888; border-bottom-color: #ccc; }
  .pill { background: #fff4e6; border-color: #c60; color: #c60; }
  .pill.hold { background: #fff8e6; border-color: #a50; color: #a50; }
  .chev { color: #bbb; }
  .hdr { border-bottom-color: #ccc; }
  .hdr h1 { color: #111; }
  .hdr .sub { color: #999; }
  .ftr { color: #bbb; }
  .tree-chev { color: #bbb; }
  .tree-page .tp { color: #111; }
  .tree-page .tp-knobs { color: #999; }
  .tree-page-sep { color: #bbb; }
  .tree-sel { color: #999; }
  .p2-hdr { border-bottom-color: #ccc; }
  .p2-hdr h2 { color: #111; }
  .global-item { background: #f8f8f8; border-color: #ddd; }
  .global-item .gi-name { color: #c60; }
  .global-item .gi-desc { color: #888; }
  .global-box h3 { color: #888; }
}
"""


def render_device_diagram(tap_map: dict, hold_map: dict) -> str:
    """SVG-free device diagram using positioned divs."""
    # Reverse maps for annotation
    tap_labels: dict[str, str] = {}
    for b, v in tap_map.items():
        name = b.removeprefix("BTN_")
        tap_labels[name] = view_label(v)
    hold_labels: dict[str, str] = {}
    for b, v in hold_map.items():
        name = b.removeprefix("BTN_")
        hold_labels[name] = view_label(v)

    parts: list[str] = []

    # LCD
    parts.append(
        '<div class="lcd" style="left:140px;top:40px;width:150px;height:150px;">'
        '240×240 lcd</div>'
    )

    # Left side: MASTER, SELECT, PRESETS, ALGO, OCT-/OCT+
    parts.append('<div class="pot" style="left:16px;top:20px;">MASTER</div>')

    encs_left = [
        ("SELECT", 50, 100, True),
        ("PRESETS", 20, 190, True),
        ("ALGO", 76, 190, True),
    ]
    for name, x, y, active in encs_left:
        cls = "enc active" if active else "enc"
        parts.append(f'<div class="{cls}" style="left:{x}px;top:{y}px;">{name}</div>')

    parts.append(
        '<div class="btn" style="left:16px;top:248px;width:52px;">OCT-</div>'
    )
    parts.append(
        '<div class="btn" style="left:74px;top:248px;width:52px;">OCT+</div>'
    )

    # Right side: K1-K4 encoders
    for i, x in enumerate([310, 340, 370, 400]):
        parts.append(
            f'<div class="enc active" style="left:{x - 10}px;top:30px;width:26px;'
            f'height:26px;font-size:7px;">K{i+1}</div>'
        )

    # Right side: button rows (6+6)
    row1 = ["FX", "SCL", "ENV", "LFO", "EDIT", "GLO"]
    row2 = ["HOME", "SAVE", "ARP", "SEQ", "PLAY", "REC"]
    for row_idx, row in enumerate([row1, row2]):
        y = 80 + row_idx * 36
        for col_idx, name in enumerate(row):
            x = 300 + col_idx * 20
            is_nav = name in tap_labels or name in hold_labels
            cls = "btn nav" if is_nav else "btn"
            parts.append(
                f'<div class="{cls}" style="left:{x}px;top:{y}px;'
                f'width:18px;font-size:6px;">{name}</div>'
            )
            # Annotation: tap/hold labels
            ann_parts = []
            if name in tap_labels:
                ann_parts.append(f'▸ {tap_labels[name]}')
            if name in hold_labels:
                ann_parts.append(f'hold ▸ {hold_labels[name]}')
            if ann_parts:
                ann = " ".join(ann_parts)
                parts.append(
                    f'<div class="label" style="left:{x}px;top:{y + 21}px;'
                    f'font-size:6px;color:#f90;">{esc(ann)}</div>'
                )

    # Keyboard
    parts.append(
        '<div class="keys" style="left:16px;top:290px;width:390px;">27 keys</div>'
    )

    return f'<div class="device">{"".join(parts)}</div>'


def render_control_table(nav: dict, page_controls: dict, page_details: dict,
                         config: set[str]) -> str:
    """Dense one-row-per-page table with button→view→page→knobs chain."""
    tap_map = nav["tap_map"]
    hold_map = nav["hold_map"]

    # Build reverse: view -> (button_name, is_hold)
    view_to_btn: dict[str, tuple[str, bool]] = {}
    for b, v in tap_map.items():
        view_to_btn[v] = (b.removeprefix("BTN_").lower(), False)
    for b, v in hold_map.items():
        if v not in view_to_btn:
            view_to_btn[v] = (b.removeprefix("BTN_").lower(), True)

    rows: list[str] = []
    rows.append(
        "<tr><th></th><th>page</th>"
        "<th>sel</th><th>algo</th>"
        "<th>k1</th><th>k2</th><th>k3</th><th>k4</th>"
        "<th>buttons</th></tr>"
    )

    seen: set[str] = set()
    dot = '<span class="empty">·</span>'

    for view, pages in nav["view_groups"].items():
        active_pages = []
        for p in pages:
            sym = p["symbol"]
            if sym not in seen and _guards_met(p["guards"], config):
                seen.add(sym)
                active_pages.append(p)
        if not active_pages:
            continue

        btn_name, is_hold = view_to_btn.get(view, ("", False))

        for i, p in enumerate(active_pages):
            sym = p["symbol"]
            d = page_details.get(sym, {})
            title = d.get("title") or d.get("name") or sym
            c = page_controls.get(sym, {"knobs": {}, "buttons": []})
            knobs = c["knobs"]

            if i == 0:
                if is_hold:
                    pill = (f'<span class="pill hold">{esc(btn_name.upper())}</span>'
                            f'<span class="chev"> hold ▸</span>')
                elif btn_name:
                    pill = (f'<span class="pill">{esc(btn_name.upper())}</span>'
                            f'<span class="chev"> ▸</span>')
                else:
                    pill = f'<span class="empty">·</span>'
                nav_cell = f"<td>{pill}</td>"
                tr_class = ' class="view-row"'
            else:
                nav_cell = "<td></td>"
                tr_class = ""

            knob_cells = []
            for enc_id in range(6):
                entry = knobs.get(enc_id)
                if entry is None:
                    knob_cells.append(f"<td>{dot}</td>")
                else:
                    label = entry[0] if isinstance(entry, tuple) else entry
                    knob_cells.append(
                        f'<td class="knob-val">{esc(label)}</td>' if label
                        else f"<td>{dot}</td>"
                    )

            btns = c.get("buttons") or []
            if btns:
                btn_pills = " ".join(
                    f'<span class="pill sm">{esc(b.removeprefix("BTN_"))}</span>'
                    for b in btns
                )
                btn_td = f"<td>{btn_pills}</td>"
            else:
                btn_td = f"<td>{dot}</td>"

            row = (
                f"<tr{tr_class}>"
                f"{nav_cell}"
                f'<td class="page-cell">{esc(title)}</td>'
                f"{''.join(knob_cells)}"
                f"{btn_td}</tr>"
            )
            rows.append(row)

    return f'<div class="ctl-table"><table>{"".join(rows)}</table></div>'


def render_hierarchy(nav: dict, page_controls: dict, page_details: dict,
                     config: set[str]) -> str:
    """Page 2: navigation tree + global controls."""
    tap_map = nav["tap_map"]
    hold_map = nav["hold_map"]

    # Build view -> (button, is_hold) + view -> (button, is_hold) for holds
    view_entries: list[tuple[str, str, bool]] = []  # (view, button, is_hold)
    seen_views: set[str] = set()
    for b, v in tap_map.items():
        btn = b.removeprefix("BTN_").lower()
        if v not in seen_views:
            view_entries.append((v, btn, False))
            seen_views.add(v)
    for b, v in hold_map.items():
        btn = b.removeprefix("BTN_").lower()
        if v not in seen_views:
            view_entries.append((v, btn, True))
            seen_views.add(v)
    # Add views with no button
    for v in nav["view_groups"]:
        if v not in seen_views:
            view_entries.append((v, "", False))
            seen_views.add(v)

    dot = '<span class="empty">·</span>'
    tree_rows: list[str] = []
    seen_pages: set[str] = set()

    for view, btn, is_hold in view_entries:
        pages = nav["view_groups"].get(view, [])
        active = [p for p in pages
                  if p["symbol"] not in seen_pages
                  and _guards_met(p["guards"], config)]
        for p in active:
            seen_pages.add(p["symbol"])
        if not active:
            continue

        vl = view_label(view)

        # Button pill
        if btn and is_hold:
            btn_html = f'<span class="pill hold">{esc(btn.upper())}</span> <span style="font-size:9px;color:#c70;">hold</span>'
        elif btn:
            btn_html = f'<span class="pill">{esc(btn.upper())}</span>'
        else:
            btn_html = '<span class="empty" style="font-size:11px;">·</span>'

        # Page list: inline with · separators
        page_parts: list[str] = []
        for idx, p in enumerate(active):
            sym = p["symbol"]
            d = page_details.get(sym, {})
            title = d.get("title") or d.get("name") or sym
            c = page_controls.get(sym, {"knobs": {}, "buttons": []})
            knobs = c["knobs"]
            knob_parts = []
            for enc_id in (2, 3, 4, 5):
                entry = knobs.get(enc_id)
                if entry:
                    label = entry[0] if isinstance(entry, tuple) else entry
                    if label:
                        knob_parts.append(label)
            knob_str = " · ".join(knob_parts) if knob_parts else ""
            knob_td = f' <span class="tp-knobs">{esc(knob_str)}</span>' if knob_str else ""
            page_parts.append(f'<span class="tp">{esc(title)}</span>{knob_td}')

        pages_html = '<span class="tree-page-sep"> · </span>'.join(page_parts)

        sel_hint = ""
        if len(active) > 1:
            sel_hint = '<div class="tree-sel">⟳ select encoder cycles pages</div>'

        tree_rows.append(f"""<div class="tree-row">
  <div class="tree-btn">{btn_html}</div>
  <div class="tree-chev">▸</div>
  <div class="tree-pages"><div class="tree-page">{pages_html}</div>{sel_hint}</div>
</div>""")

    # Split into two columns for balance
    mid = (len(tree_rows) + 1) // 2
    col1 = "".join(tree_rows[:mid])
    col2 = "".join(tree_rows[mid:])

    # Global controls
    globals_html = """<div class="global-box">
<h3>always active</h3>
<div class="global-grid">
  <div class="global-item">
    <div class="gi-name">presets</div>
    <div class="gi-desc">encoder · cycle presets in current engine</div>
  </div>
  <div class="global-item">
    <div class="gi-name">master</div>
    <div class="gi-desc">potentiometer · hardware volume</div>
  </div>
  <div class="global-item">
    <div class="gi-name">oct- / oct+</div>
    <div class="gi-desc">buttons · shift keyboard octave</div>
  </div>
  <div class="global-item">
    <div class="gi-name">play</div>
    <div class="gi-desc">button · play/stop sequencer</div>
  </div>
  <div class="global-item">
    <div class="gi-name">rec</div>
    <div class="gi-desc">button · arm/disarm recording</div>
  </div>
  <div class="global-item">
    <div class="gi-name">select</div>
    <div class="gi-desc">encoder · cycle pages within current view</div>
  </div>
  <div class="global-item">
    <div class="gi-name">algo</div>
    <div class="gi-desc">encoder · context-dependent (engine, track)</div>
  </div>
  <div class="global-item">
    <div class="gi-name">keyboard</div>
    <div class="gi-desc">27 keys · play notes, confirm/cancel in dialogs</div>
  </div>
</div></div>"""

    return f"""<div class="page-break">
<div class="p2-hdr">
  <h2>navigation · page hierarchy</h2>
  <span class="sub">button ▸ view ▸ pages (select encoder cycles within a view)</span>
</div>
<div class="tree-cols">
  <div class="tree-col">{col1}</div>
  <div class="tree-col">{col2}</div>
</div>
{globals_html}
</div>"""


def build_html(shell: str, defconfig: str) -> str:
    shell_dir = ROOT / "firmware" / "src" / "ui" / "shells" / shell
    config = load_defconfig(defconfig)
    nav = load_nav_map(shell)
    page_details = parse_page_details(shell_dir)
    page_controls = parse_page_controls(shell_dir)

    tap_map = nav["tap_map"]
    hold_map = nav["hold_map"]
    today = date.today().isoformat()

    device = render_device_diagram(tap_map, hold_map)
    table = render_control_table(nav, page_controls, page_details, config)
    hierarchy = render_hierarchy(nav, page_controls, page_details, config)

    return f"""<!DOCTYPE html>
<html lang="en"><head><meta charset="utf-8">
<meta name="viewport" content="width=1600">
<title>{esc(shell)} controls</title>
<style>{CSS}</style></head><body>
<div class="hdr">
  <h1>{esc(shell)} — controls</h1>
  <span class="sub">fm-1 synthesizer · {today} · {esc(defconfig)}</span>
</div>
<div class="bands">
  {device}
  {table}
</div>
{hierarchy}
<div class="ftr">generated from firmware source · do not edit</div>
</body></html>
"""


def render_pdf(html_path: Path, pdf_path: Path) -> None:
    import os
    import shutil
    from playwright.sync_api import sync_playwright

    with sync_playwright() as p:
        chromium_path = os.environ.get("CHROMIUM_PATH") or shutil.which("chromium")
        launch_kw: dict = dict(headless=True)
        if chromium_path and os.path.isfile(chromium_path):
            launch_kw["executable_path"] = chromium_path
        browser = p.chromium.launch(**launch_kw)
        page = browser.new_page(viewport={"width": 1600, "height": 900})
        page.goto(f"file://{html_path.resolve()}")
        page.wait_for_load_state("networkidle")
        page.pdf(
            path=str(pdf_path),
            width="1600px",
            height="900px",
            print_background=True,
        )
        browser.close()


def generate(shell: str, defconfig: str, html_only: bool) -> None:
    out_dir = ROOT / "docs" / "ui" / "shells" / shell
    out_dir.mkdir(parents=True, exist_ok=True)
    html_path = out_dir / "cheatsheet.html"
    html_path.write_text(build_html(shell, defconfig), encoding="utf-8")
    print(f"wrote {html_path.relative_to(ROOT)}")
    if html_only:
        return
    pdf_path = out_dir / "cheatsheet.pdf"
    render_pdf(html_path, pdf_path)
    print(f"wrote {pdf_path.relative_to(ROOT)}")


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--shell", default="modd", help="UI shell (default: modd)")
    ap.add_argument("--defconfig", default="modd_core_emu",
                    help="defconfig used to filter pages (default: modd_core_emu)")
    ap.add_argument("--html-only", action="store_true",
                    help="write the HTML only (no Playwright needed)")
    args = ap.parse_args()
    generate(args.shell, args.defconfig, args.html_only)


if __name__ == "__main__":
    main()
