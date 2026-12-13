<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="assets/logo-dark.png">
    <source media="(prefers-color-scheme: light)" srcset="assets/logo-light.png">
    <img src="assets/logo-light.png" alt="modd" width="480">
  </picture>
</p>

<p align="center"><strong>Build FM-1 shells and skins and firmware. Test in the emulator or on hardware.</strong></p>

[![CI](https://img.shields.io/github/actions/workflow/status/dimmkirr/modd/dev.yml?branch=main)](https://github.com/dimmkirr/modd/actions)
[![License](https://img.shields.io/github/license/dimmkirr/modd)](LICENSE)

A modular firmware framework for the M-VAVE FM-1 synthesizer. Bring features
from any FM-1 firmware into one configurable source tree: WiFi, USB tethering,
a file browser, direct-API tests, and a shell and skin system. Two shells ship today
(modd, the default, and Felucca) and nine community firmwares are
vendored for reference and reuse.

### How modd compares

Most FM-1 firmwares are monoliths: you use all of one or none of it.
modd's [adapter contracts](firmware/contracts/) and
[Kconfig build system](Kconfig) let you mix modules from different
firmwares, enable WiFi or USB storage, and test the result in the
emulator. The default build uses Melodee's audio core with FMLab's FM6
and four Felucca-Engines.

See the [full comparison](docs/COMPARISON.md) against all 9 community
firmwares, covering connectivity, audio engines, theming, testing,
and modularity.

## Features

### Adapter contracts

28 [`modd_*.h`](firmware/contracts/) headers define every interface between
modules: audio state, MIDI events, network status, settings, storage, dock
modules, USB audio, BLE, OTA. No other FM-1 firmware defines a comparable set of
inter-module contracts. Your shell or engine reads firmware state through
contracts, never hardware registers.

### Full UI testability

Every page, button, encoder, parameter and LCD pixel is reachable through a
REST API — in the emulator and on real hardware. The same HTTP routes drive
both: the emulator exposes them over TCP, the
[SysEx proxy](docs/TESTING.md#hardware-testing-sysex-proxy) mirrors them
over a USB data cable.

```sh
task test:api              # build, boot in fm1-live, run the API tests
task flash -- --api        # flash hardware, start the SysEx HTTP proxy
curl localhost:8100/api/screenshot.png   # 240×240 PNG of the real LCD
```

### Connectivity

- **WiFi**: WPA2-PSK STA, RF calibration, SDIO transport ([20 files](firmware/src/wifi/))
- **USB tethering**: Apple USB tethering (ipheth) for wired networking via iPhone<sup>1</sup> ([usbnet.c](firmware/src/usb/net/usbnet.c))
- **USB disk**: FAT filesystem, mass storage, hub enumeration ([firmware/src/udisk/](firmware/src/udisk/), [firmware/src/usb/](firmware/src/usb/))
- **List widget**: scrolling list over any source: USB directory, dock instruments, HTTP index (planned) ([modd_list.h](firmware/contracts/modd_list.h))

WiFi and USB ethernet can auto-start or be disabled in config; link priority
election (wired > WiFi > tethering), async HTTP, weather pixel-art,
and LLM inference run on top of lwIP. The WiFi driver's RF and
hardware layers are
[clean-room](docs/hardware/wifi/CLEAN_ROOM_METHODOLOGY.md) from register specs
and protocol documentation; upper layers use public standards and
permissive-licensed code (see the
[layer table](docs/hardware/wifi/CLEAN_ROOM_METHODOLOGY.md#layers-and-their-sources)).

### Theming system

Implement three render hooks (`render_header`, `render_footer`, `render_card`),
map buttons to views with a declarative controls struct, add pages with toast
notifications and scrolling lists. Auto-generated docs with emulator screenshots
verify your shell in CI. Two shells ship: modd (the default, drawn with LVGL v9.6
widgets) and Felucca (modd's own LVGL pages in the Felucca layout, with hugelton's engines and several of its files included from the upstream source; docs/UPSTREAM_ORIGINS.md lists which files are copies). Melodee provides the
LCD driver the modd shell draws through.

- Layout vtable: [`firmware/src/ui/ui_layout.h`](firmware/src/ui/ui_layout.h)
- Per-skin controls: [`firmware/src/ui/shells/modd/controls.c`](firmware/src/ui/shells/modd/controls.c)
- Shell and skin docs: [`docs/ui/shells/`](docs/ui/shells/)

<!-- shell-screenshots:start -->
<p>
  <img src="docs/ui/shells/modd/screenshots/home.png" alt="modd home" width="240">
  <img src="docs/ui/shells/modd/screenshots/files.png" alt="modd files" width="240">
  <img src="docs/ui/shells/modd/screenshots/disk.png" alt="modd disk" width="240">
  <img src="docs/ui/shells/modd/screenshots/settings_net_wifi.png" alt="modd wifi config" width="240">
  <img src="docs/ui/shells/modd/screenshots/wx.png" alt="modd weather" width="240">
  <img src="docs/ui/shells/modd/screenshots/demo.png" alt="modd demo" width="240">
</p>

<details><summary>Settings tabs</summary>
<p>
  <img src="docs/ui/shells/modd/screenshots/settings_display.png" alt="settings display" width="240">
  <img src="docs/ui/shells/modd/screenshots/settings_midi.png" alt="settings midi" width="240">
  <img src="docs/ui/shells/modd/screenshots/settings_hw.png" alt="settings hw" width="240">
  <img src="docs/ui/shells/modd/screenshots/settings_net.png" alt="settings net" width="240">
</p>
</details>

<details><summary>Color palettes</summary>
<p>
  <img src="docs/ui/shells/modd/screenshots/palette_00.png" alt="palette_00" width="160">
  <img src="docs/ui/shells/modd/screenshots/palette_01.png" alt="palette_01" width="160">
  <img src="docs/ui/shells/modd/screenshots/palette_02.png" alt="palette_02" width="160">
  <img src="docs/ui/shells/modd/screenshots/palette_03.png" alt="palette_03" width="160">
  <img src="docs/ui/shells/modd/screenshots/palette_04.png" alt="palette_04" width="160">
  <img src="docs/ui/shells/modd/screenshots/palette_05.png" alt="palette_05" width="160">
  <img src="docs/ui/shells/modd/screenshots/palette_06.png" alt="palette_06" width="160">
  <img src="docs/ui/shells/modd/screenshots/palette_07.png" alt="palette_07" width="160">
  <img src="docs/ui/shells/modd/screenshots/palette_08.png" alt="palette_08" width="160">
  <img src="docs/ui/shells/modd/screenshots/palette_09.png" alt="palette_09" width="160">
</p>
</details>
<!-- shell-screenshots:end -->

Screenshots are captured automatically by the docs tasks. CI publishes the
latest set on main pushes. See the full screenshot gallery for
[modd](docs/ui/shells/modd/THEME.md).

<sup>1</sup> iPhone tethering is still being tested.

## Quick start

Install [mise](https://mise.jdx.dev/getting-started.html), then:

```sh
git clone https://github.com/dimmkirr/modd && cd modd
mise trust && mise install
mise exec -- uv sync --locked
mise exec -- task build
mise exec -- task test:api          # see your firmware run in the emulator
```

The build downloads the JieLi toolchain and SDK when needed and writes
`build/modd/modd.fwsc`. The compiler runs on x86-64 Linux; macOS builds use
Docker, and ARM Linux uses QEMU (see [docs/DEVELOPMENT.md](docs/DEVELOPMENT.md#toolchains-open-default-and-jieli) for runner details).

> **Early development:** the firmware builds and boots in the emulator.
> Audio integration and musical workflows are still in progress.

## Move modules around

1. **Enable or disable a module.** Run `task config`, toggle a `CONFIG_*`
   symbol, rebuild. This is how you add WiFi, BLE, or an extra engine.
2. **Swap an upstream implementation.** Kconfig radio choices select which
   upstream provides a module (e.g. `CONFIG_HAL_SYS_MELODEE` vs
   `CONFIG_HAL_SYS_FELUCCA`). The adapter contract stays the same.
3. **Add your own module.** Write a `.c` file that conforms to the relevant
   `modd_*.h` contract, add a `CONFIG_*` guard, wire it into `modd.c`.
   See [AGENTS.md](AGENTS.md) for the full walkthrough.

## Testing

Two layers, both via Taskfile:

| Layer | Command | What it covers |
|-------|---------|----------------|
| Unit | `task test:unit` | Config generation, packaging, tooling |
| API | `task test:api` | Emulator boot, pages, input, audio, USB safety, network, LCD assertions, screenshots |

Direct-API and 400+ unit tests across 11 categories: audio, BLE, boot, build,
RPC, debug, dock, network, UI, USB, and WiFi. See
[docs/TESTING.md](docs/TESTING.md).

## Vendored upstreams

Nine community firmwares pinned via [vendir](vendir.yml):
[Felucca](https://github.com/hugelton/Felucca),
[Melodee](https://github.com/keremimo/melodee),
[SLOOP](https://github.com/isod89/sloop-fm1),
[JIANT](https://github.com/juanjiant-bit/JIANT),
[FMLab](https://github.com/jsmith13/fm_lab),
[fm1-dock](https://github.com/joakimeriksson/fm1-dock),
[Skiff](https://github.com/illuminus5/skiff),
[Optimist](https://github.com/w0ts/optimist),
and [fm1-base](https://github.com/charlesvestal/fm1-base).
Plus [lwIP](https://github.com/lwip-tcpip/lwip) and FatFs.

Any FM-1 firmware that builds with the JieLi toolchain can be added the same
way. See [AGENTS.md](AGENTS.md#adding-upstream-firmware) for the steps.

## Contribute

Help build a shell, integrate an engine or module, or add tests for a
supported combination. Include the configuration and test results with your
contribution, and retain upstream credits and license notices. Start with:

- [Layout vtable](firmware/src/ui/ui_layout.h) and [existing shells](firmware/src/ui/shells/)
- [Adapter contracts](firmware/contracts/) (`modd_*.h` headers)
- [Configuration](Kconfig) and [firmware entry point](firmware/src/modd.c)
- [Build tasks](Taskfile.yml)

Looking for ready-to-flash firmware with working audio? See the
[FM-1 community firmware catalog](https://github.com/aroum/fm1-custom-fw)
for Felucca, Melodee, SLOOP, and other standalone builds.

## Credits and license

Built on the work of the FM-1 community:

| Author | Contribution |
|--------|-------------|
| [hugelton](https://github.com/hugelton) | [Felucca](https://github.com/hugelton/Felucca) firmware and [Felucca-Engines](https://github.com/hugelton/Felucca-Engines) (MIT) |
| [keremimo](https://github.com/keremimo) | [Melodee](https://github.com/keremimo/melodee) firmware |
| [isod89](https://github.com/isod89) | [SLOOP](https://github.com/isod89/sloop-fm1) firmware |
| [juanjiant-bit](https://github.com/juanjiant-bit) | [JIANT](https://github.com/juanjiant-bit/JIANT) firmware |
| [joakimeriksson](https://github.com/joakimeriksson) | [fm1-dock](https://github.com/joakimeriksson/fm1-dock) module host, debug DAP, deploy tools; [fm1-emu](https://github.com/joakimeriksson/fm1-emu) FM-1 emulator |
| [charlesvestal](https://github.com/charlesvestal) | [fm1-base](https://github.com/charlesvestal/fm1-base) WiFi reference (MPL-2.0) |
| [jsmith13](https://github.com/jsmith13) | [FMLab](https://github.com/jsmith13/fm_lab) FM6 engine |
| [illuminus5](https://github.com/illuminus5) | [Skiff](https://github.com/illuminus5/skiff) firmware |
| [w0ts](https://github.com/w0ts) | [Optimist](https://github.com/w0ts/optimist) modular synth platform (29 engines, BLE, WiFi) |

[GPL-3.0-only](LICENSE). Components with other licenses retain their notices;
see [Third-party components](THIRD_PARTY.md).
