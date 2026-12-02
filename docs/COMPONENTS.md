# Components

## Module dependency graph

<!-- module-diagram:start -->
```mermaid
%%{init: {"flowchart": {"curve": "step"}} }%%
flowchart TB
    AUDIO["<b>Audio</b><br/><small>Core · Effects · Engines · Scales · Sequencer</small>"]
    BLE["<b>BLE</b><br/><small>midi · central · hid · bond · diag · file_transfer</small>"]
    BOOT["<b>Boot</b><br/><small>Loader · OTA</small>"]
    DEBUG["<b>Debug</b><br/><small>emu · log · log_buf · dap · framebuffer</small>"]
    FLASH["<b>FLASH</b><br/><small>map_fm1</small>"]
    HAL["<b>HAL</b><br/><small>sys · irq · gpio · time · lcd · input<br/>flash · uart · usb · timer · mc<br/>cache · clock · power · eq · led_pwm · ble_rf</small>"]
    MIDI["<b>MIDI</b><br/><small>UART Transport · Routing<br/>Editor · Console</small>"]
    NET["<b>Network</b><br/><small>lwIP · HTTP · TLS (BearSSL) · OTA HTTP · LLM · Weather</small>"]
    USB["<b>USB</b><br/><small>Device Driver · USB Audio · Host Controller · Network · UDisk</small>"]
    SCHED["<b>Scheduler</b><br/><small>stack_canary</small>"]
    STORAGE["<b>Storage</b><br/><small>Flash · Settings · Dock modules</small>"]
    UI["<b>UI</b><br/><small>Shell · Skin · Controls · page_demo · RPC · Settings Menu</small>"]
    WIFI["<b>WiFi</b><br/><small>STA · WPA · default_on · autojoin · nonfree · in_shared_pool</small>"]

    BOOT -.-> STORAGE
    BOOT -.-> USB
    MIDI --> AUDIO
    MIDI -.->|transport| BLE
    UI --> AUDIO
    UI --> STORAGE
    UI --> MIDI
    UI -.->|pages| NET
    UI -.->|pages| DEBUG
    NET -.->|netif| WIFI
    NET -.->|netif| USB
    NET --> SCHED
    WIFI -.->|mutex| BLE
    STORAGE -.-> AUDIO
    STORAGE -.-> USB
    UI -.-> HAL
    UI -.-> USB
    UI -.-> BLE
    BOOT --> FLASH
    DEBUG --> USB
    MIDI --> USB
    STORAGE --> FLASH
    WIFI --> DEBUG
    WIFI --> SCHED
    AUDIO --> HAL
    BLE --> HAL
    BOOT --> HAL
    DEBUG --> HAL
    FLASH --> HAL
    MIDI --> HAL
    NET --> HAL
    USB --> HAL
    SCHED --> HAL
    STORAGE --> HAL
    WIFI --> HAL
```
<!-- module-diagram:end -->

> Solid arrows: hard dependency. Dashed arrows: optional/conditional.

## Terminology

| Tier | What it answers | Kconfig pattern | Example |
|------|-----------------|-----------------|---------|
| **Module** | What domain? | top-level `menu` + `CONFIG_*` | Audio, UI, MIDI, USB, Network, WiFi, BLE, HAL |
| **Component** | What thing? | `CONFIG_ENGINE_FM6`, `CONFIG_OTA` | FM6, Shell, Weather, Effects, OTA |
| **Upstream** | Whose code? (omit if native) | `choice` radio / `CONFIG_*_FELUCCA` | Felucca, Melodee, SLOOP, Optimist, FMLab |

Qualifiers (orthogonal to the tiers):

| Qualifier | What it answers | Example |
|-----------|-----------------|---------|
| **Capability** | What gates it on/off? | `CONFIG_WEATHER`, `CONFIG_BLE`, `CONFIG_ENGINE_FM6` |
| **Contract** | What interface does it implement? | `modd_page.h`, `modd_engine.h`, `modd_fx.h` |

### Provenance classes

This page has no class column. The class of each layer (INCLUDED, PATCHED, COPIED, REDUCED, REWRITTEN, OTHER UPSTREAM) is defined in [docs/PORTING.md](PORTING.md#classes), and each file derived from an upstream is listed with its class and approval status in [docs/UPSTREAM_ORIGINS.md](UPSTREAM_ORIGINS.md). Surveyed for the Felucca build `modd_felucca_emu` on 2026-11-23: the engines Analog, Noise, LoFi, Trio, Phase, Wheel, Grain, Sample, Slice and ADPCM are INCLUDED; the audio stack (core, params, mod matrix, slicer, effects, mixer) is INCLUDED with `CONFIG_AUDIO_FELUCCA_STACK_INCLUDED` (2026-11-24; `fx.c` and `slicer.c` PATCHED for buffer sizes; hardware `modd_felucca` still builds the older copies); the sequencer is REDUCED; the modd shell pages are REWRITTEN (the owner has not decided whether they may stay so). Other components are not surveyed.

**Module boundary rule:** a module has its own Kconfig top-level menu AND its own directory under `firmware/src/`.

**Grouping convention:** components registered in `engines.c` are engines; components registered in `pages.c` are pages. These are naming conventions, not taxonomy tiers.

## Unity build inclusion order

Shows the `#include` order in `modd.c`. Every `.c` is compiled into a single translation unit; all functions are `static`.

```mermaid
graph TD
    subgraph "1. HAL (header-only)"
        CC["fm1_cc.h"]
        TIME["fm1_time.h"]
        SYS["fm1_sys*.h"]
        LCD["fm1_lcd_hw*.h"]
        GUARD["fm1_guard*.h"]
        GPIO["fm1_gpio.h"]
        IRQ["fm1_irq.h"]
        POWER["fm1_power.h"]
        AUDIO_HW["fm1_audio.h + fm1_adc.h"]
        INPUT_HW["fm1_input*.h"]
        FLASH_HW["fm1_flash*.h"]
        UART_HW["fm1_uart*.h"]
        USB_HW["fm1_usb*.h"]
        MC_HW["fm1_multicore*.h"]
    end

    subgraph "2. Runtime"
        LIBC["libc.c"]
        LCD_DRV["lcd.c driver"]
        FONT["font5x7 + boot_text"]
        LOGO["boot_logo.c"]
        MANIFEST["manifest.h"]
    end

    subgraph "2b. MODD_USB_MIDI define"
        USB_FLAG["#define MODD_USB_MIDI<br/><small>before adapters, gates midi stub</small>"]
    end

    subgraph "3. Adapters"
        A_AUDIO["modd_audio.h"]
        A_SEQ["modd_seq.h"]
        A_FX["modd_fx.h"]
        A_MIDI["modd_midi.h"]
        A_STOR["modd_storage.h"]
        A_MOD["modd_mod.h"]
        A_PAGE["modd_page.h"]
    end

    subgraph "4. Engine plugins"
        FE_TAB["fe_tables.h"]
        DSP["dsp.c"]
        ENG["engines.c"]
    end

    subgraph "5. USB driver + OTA"
        USB_DRV["ports/melodee/usb/usb.c<br/><small>MIDI IN/OUT, SysEx, UBOOT</small>"]
        OTA_ADAPT["modd_ota.h<br/><small>flash hooks (CONFIG_OTA)</small>"]
        OTA_CORE["boot/ota.c<br/><small>M-UPGRADE protocol</small>"]
    end

    subgraph "5b. ISR timing globals"
        ISR_TIMING["fm1_audio_irq_start_ticks<br/>fm1_audio_irq_elapsed_ticks<br/><small>non-static, used by fm1_isr.S</small>"]
    end

    subgraph "5c. Scheduler (CONFIG_SCHED)"
        SCHED_CORE["sched/sched.c<br/><small>round-robin, yield, sleep_ms</small>"]
        CTX_S["sched/ctx.S<br/><small>context switch (asm)</small>"]
    end

    subgraph "6. Core (CONFIG_CORE_*)"
        CORE_STUBS["core/*/stubs.c"]
        PARAMS["core/*/params.c"]
        VOICE["core/*/voice.c"]
        CORE_FX["core/*/fx.c"]
        CORE_SEQ["core/*/seq.c"]
        CORE_INIT["core/*/init.c"]
        CORE_AUDIO["audio/audio.c<br/><small>DMA ISR + mix_block</small>"]
    end

    subgraph "7. UI"
        GFX["gfx.c"]
        SHELL["ui shell + pages"]
    end

    subgraph "8. Main / Scheduler tasks"
        MAIN["fm1_main()"]
        TASKS["usb_task · settings_task<br/>services_task · ui_task<br/>wifi_task"]
    end
```

## HAL

Registers and low-level hardware access. Header-only. No logic, no state.

### Common (always included)

- `fm1_cc.h` (compiler intrinsics)
- `fm1_time.h` (tick counter, delays, watchdog)
- `fm1_gpio.h` (pin mux, read/write)
- `fm1_irq.h` (interrupt controller)

### Upstream (pick one per slot via Kconfig)

| Component | Felucca | SLOOP | Melodee |
|---|---|---|---|
| sys | yes | yes | yes |
| irq | yes | yes | yes |
| lcd | yes | shared w/ Melodee | yes |
| input | yes | yes | yes |
| guard | yes | yes | yes |
| flash | yes | yes | yes |
| uart | yes | shared w/ Felucca | yes |
| usb | yes | shared w/ Felucca | yes |
| timer | yes | shared w/ Felucca | yes |
| multicore | yes | yes | yes |

### Extensions (optional)

- **Melodee**: cache, clock, power, eq, led_pwm
- **Optimist**: ble_rf
- **Felucca**: led_anim

## USB

USB MIDI device class with SysEx protocol. Compiled independently of the audio core so that every firmware config can be reflashed over USB.

Enabled by `CONFIG_USB`. Always on in all defconfigs.

### What it provides

- USB enumeration (EP0 control, EP1 bulk MIDI)
- MIDI IN/OUT ring buffers
- SysEx assembly and dispatch
- **UBOOT soft key** (`F0 22 24 35 7D F7`): app-initiated bootloader entry for reflashing
- Optional CDC-ACM serial (`MELODEE_CDC`)
- Optional USB Audio class (`CONFIG_USB_AUDIO`, Melodee only)
- Optional OTA update over SysEx (`MELODEE_OTA`)

### Data flow

```mermaid
sequenceDiagram
    participant Host as Host (DAW/Flasher)
    participant EP0 as USB EP0
    participant EP1 as USB EP1
    participant Ring as MIDI Ring
    participant Main as Main Loop

    Host->>EP0: SET_CONFIGURATION
    EP0-->>Host: ACK (enumerated)

    Host->>EP1: MIDI note/CC
    EP1->>Ring: midi_in_push()
    Main->>Ring: midi_in_pop()

    Host->>EP1: SysEx F0 22 24 35 7D F7
    EP1->>Main: usb.uboot_req = 1
    Main->>Main: usb_detach() + fm1_enter_uboot()
```

### Integration in the main loop

```c
// startup
usb_start();

// main loop
usb_poll();
usb_retry(fm1_ms);
if (usb.uboot_req) {
    usb_detach();
    fm1_delay_ms(30);
    fm1_enter_uboot();
}
```

### Source

- HAL: `firmware/hal/fm1_usb.h` (register-level, USB0 peripheral)
- Driver: `firmware/ports/melodee/usb/usb.c` (~1000 lines, Melodee upstream)
- Adapter guard: `firmware/contracts/modd_midi.h` (`MODD_USB_MIDI` flag avoids stub conflict)

## Audio

Voice allocator, render pipeline, DMA half-buffer (128 samples @ 44.1kHz stereo), mixer. The signal chain: main loop input scan -> page key handler -> voice allocator (`trk_note_on`) -> engine `note_on` -> DMA ISR calls `mix_block` -> engine `render` per voice -> I2S output.

Enabled by `CONFIG_AUDIO`. Requires `fm1_irq_enable_all()` after `audio_init()` or the ALNK0 DMA ISR never fires. Optionally uses `CONFIG_DUAL_CORE` for render on core 1.

### Core (`CONFIG_CORE_*`, atomic radio choice)

The core is an unsplittable unit: params + voice + seq + fx + mix + mod. Each core lives in `firmware/src/core/<upstream>/` as thin adapters that `#include` the upstream files unchanged, plus `firmware/src/core/modd/` for modd's own stubs/forks.

- **Felucca** (`CONFIG_CORE_FELUCCA`): `core/felucca/{stubs,params,voice,fx,seq,init}.c` — 8+6 voices (14 total)
- **modd** (`CONFIG_CORE_MODD`): `core/modd/{params,voice,seq}.c` — reduced forks, inherits best from all upstreams later
- **SLOOP**: inherited from Felucca (not yet implemented)
- **Melodee**: 18 budget units, FPU, per-voice cost (not yet implemented)

### Engines (pick any combination)

Engines implement the `engine_t` vtable. Each compiles in/out independently via `CONFIG_ENGINE_*`.

#### Multiple upstreams

- **FM6**: Felucca | Melodee (FPU, MARK I/MODERN/OPL modes)
- **Drum**: Felucca (GM) | SLOOP | Melodee (808/909/SID)

#### Felucca upstream only

Analog (ported), Digital, Phase, Sample, Granular, LoFi, Trio, Tonewheel, Formant, Physical, Noise (ported)

#### Melodee upstream only

Prophet-5, CZ-1, SID

### Effects component (pick one upstream)

- **Felucca**
- **SLOOP**
- **Melodee**

### Modulation (optional)

- 4-slot matrix

## Sequencer

Step sequencer, pattern management, recording. Part of the atomic core (`CONFIG_CORE_*`), not independently swappable.

- **Felucca** (`core/felucca/seq.c`): 64-step, chords, ties, live loop, song chain — upstream included unchanged
- **modd** (`core/modd/seq.c`): REDUCED fork — 64-step, polymeter, parameter locks, live recording; left out song chain, motion, chords, MIDI clock
- **SLOOP**: arranger, scenes (not yet implemented)
- **Melodee**: 64-step, 8 banks, 1024 notes, recording, undo, motion, song (not yet implemented)

## MIDI

Routing, clock sync, transport control.

Requires at least one transport: `CONFIG_MIDI_UART` (TRS) or `CONFIG_USB`.

### Routing component (pick one upstream)

- **Felucca**
- **SLOOP**
- **Melodee**: multi-channel, MPC pads, clock sources

### Transports

| Transport | Kconfig | Notes |
|-----------|---------|-------|
| UART (TRS DIN) | `CONFIG_MIDI_UART` | 31.25 kbaud |
| USB MIDI | `CONFIG_USB` | Class-compliant, SysEx |
| BLE MIDI | `CONFIG_BLE` | Via Optimist BLE stack |
| USB Audio | `CONFIG_USB_AUDIO` | Melodee only, stereo/4-track capture |

## BLE

Bluetooth Low Energy protocol stack. Depends on HAL (radio registers).
Enables BLE MIDI transport in the MIDI module.

### BLE Stack (Optimist)

- Link Layer
- Host (L2CAP, ATT, SMP)
- GATT

### BT Classic (Optimist)

- BR/EDR (L2CAP, LMP, AVDTP)

## UI

Screen rendering, event dispatch, view navigation.
Enabled by `CONFIG_INPUT`.

For the cross-shell framework (view/page/element model, navigation rules, shell contract), see [UI](ui/README.md).

### Shell component (pick one upstream)

- **Felucca**: page-based shell with encoder/button dispatch
- **SLOOP**
- **Melodee**: Rubik font, track colors, 8 palettes, partial updates
- **modd** (the default): drawn with LVGL 9.6 widgets on Melodee's LCD driver; the modd palettes; HOME, Settings (MENU) on HOME hold, Weather on FX hold, Demo on FX hold again, Files and Disk (`CONFIG_UDISK`) on SAVE hold, Log on GLO hold; its own button map in `controls.c` ([modd shell](ui/shells/modd/THEME.md))

### Event flow

```
Hardware (key matrix, encoders, ADC)
  -> fm1_input_tick()           [Timer5 ISR, 10kHz]
  -> modd.c::ui_input()     [main loop, 15ms frame]
    -> fsh_key(note, vel)        -> page->key()
    -> fsh_button(id, down)      -> hold lookup -> tap lookup -> page->button()
    -> fsh_knob(id, clicks)      -> page->knob() -> SELECT fallback
```

Button dispatch is hybrid: a centralized table (`modd_controls.h`) maps
button taps and holds to page names, and per-page `knob()`/`button()`/`key()`
handlers process encoder and keyboard input. The shell tries the page handler
first; if it returns 0 (unhandled), the shell falls through to the nav table.

### Source files (Felucca upstream)

| File | Role |
|------|------|
| `firmware/contracts/modd_controls.h` | Button/encoder mapping tables (tap, hold, thresholds) |
| `firmware/contracts/modd_page.h` | Page vtable: name, draw, knob, button, key, enter, leave |
| `firmware/src/ui/felucca/ui.c` | Layout constants, includes all page files |
| `firmware/src/ui/felucca/shell.c` | Page array, navigation, input routing, draw loop |
| `firmware/src/ui/felucca/pages.c` | Page registration order |
| `firmware/src/ui/felucca/page_home.c` | HOME: engine select, track select, knob params, notes |
| `firmware/src/ui/felucca/page_params.c` | ENV, LFO, FX, SCL, EDIT, ARP, VOICE: 4-card param pages |
| `firmware/src/ui/felucca/page_seq.c` | SEQ: step sequencer display |
| `firmware/src/ui/felucca/page_mixer.c` | MIXER: per-track level controls |
| `firmware/src/ui/felucca/page_about.c` | ABOUT: firmware info (display only) |
| `firmware/src/ui/felucca/page_sys.c` | Settings View pages (conditional, `CONFIG_SYS_MENU`) |
| `firmware/src/ui/felucca/page_files.c` | FILES: USB disk browser (conditional, `CONFIG_UDISK`) |
| `firmware/src/ui/felucca/page_ble.c` | BLE: device list (conditional, `CONFIG_BLE`) |
| `firmware/src/ui/felucca/page_debug.c` | DEBUG: log viewer (conditional, `CONFIG_DEBUG_LOG`) |

### Felucca views and pages

Each button opens a view; the encoder cycles pages within that view. See [UI](ui/README.md#views) for the full view map.

**Synth views**: HOME, ENV, LFO, FX, SCL, EDIT, GLO, SAVE, ARP, SEQ
**System views**: Settings (HOME hold), Conn (GLO hold: [WiFi], [Weather], [BLE])

Pages in brackets are conditional on their Kconfig symbol.

### Physical controls

#### Encoders

| ID | Name | HOME View | Param Views (ENV, LFO, etc.) | Settings View | FILES | DEBUG |
|----|------|-----------|------------------------------|---------------|-------|-------|
| 0 | SELECT | Engine select | Page nav (CW/CCW) | Cycle value | Scroll entries | Scroll log |
| 1 | ALGO | Track select | -- | Switch pages | -- | -- |
| 2 | KNOB1 | Engine knob[0] | Param card 1 | -- | -- | -- |
| 3 | KNOB2 | Engine knob[1] | Param card 2 | -- | -- | -- |
| 4 | KNOB3 | Engine knob[2] | Param card 3 | -- | -- | -- |
| 5 | KNOB4 | Engine knob[3] | Param card 4 | -- | -- | -- |
| 6 | PRESET | -- | -- | Scroll rows | -- | -- |
| -- | MASTER | Volume (ADC) | Volume (ADC) | Volume (ADC) | Volume (ADC) | Volume (ADC) |

ALGO (ENC 1) has no knob handler on param views: it is used only on HOME
(track select) and Settings (page switch).

#### Buttons

| ID | Name | Tap action | Hold action (500ms) |
|----|------|-----------|-------------------|
| 0 | OCT- | **dead** | -- |
| 1 | OCT+ | **dead** | -- |
| 2 | FX | -> FX View | -- |
| 3 | SCL | -> SCL View | -- |
| 4 | ENV | -> ENV View | -- |
| 5 | LFO | -> LFO View | -- |
| 6 | EDIT | -> EDIT View | -- |
| 7 | GLO | -> GLO View | -> CONN View (WiFi/Weather/BLE) |
| 8 | HOME | -> HOME View | -> Settings View |
| 9 | SAVE | -> SAVE View | -- |
| 10 | ARP | -> ARP View | -- |
| 11 | SEQ | -> SEQ View | -- |
| 12 | PLAY | **dead** | -- |
| 13 | REC | **dead** | -- |

Dead buttons have no handler in the firmware. They reach `fsh_button()` but
are ignored (no tap nav, no hold nav, no page button handler).

#### Special hardware combos

- **OCT- + OCT+ held > 5 seconds**: reboots to UBOOT (in `modd.c` main
  loop, bypasses the page system entirely)

### Parameter page card layout

Each param page shows 4 cards with values. The encoders map as:

| Card position | Encoder | `fparams_knob()` id |
|--------------|---------|-------------------|
| Card 1 | ALGO (ENC 1) | 1 |
| Card 2 | KNOB1 (ENC 2) | 2 |
| Card 3 | KNOB2 (ENC 3) | 3 |
| Card 4 | KNOB3 (ENC 4) | 4 |

### Param pages: card definitions

| Page | Card 1 | Card 2 | Card 3 | Card 4 |
|------|--------|--------|--------|--------|
| ENV | ATK (ms) | DEC (ms) | SUS (%) | REL (ms) |
| LFO | LFO (%) | RATE (Hz) | SHAPE (%) | DELAY (ms) |
| FX | DST (%) | CHO (%) | DLY (%) | REV (%) |
| SCL | ROOT | SCL | OCT | TRN |
| EDIT | eng edit[0] | eng edit[1] | eng edit[2] | eng edit[3] |
| ARP | MODE | TIME | RANGE (oct) | GATE (%) |
| VOICE | VCE | HOLD | GLD (ms) | UNI |

### HOME page card layout

HOME uses a different mapping. The engine's `knob[]` descriptor selects
which parameters appear:

| Card position | Encoder | Source |
|--------------|---------|--------|
| Card 1 | KNOB1 (ENC 2) | `engine->knob[0]` |
| Card 2 | KNOB2 (ENC 3) | `engine->knob[1]` |
| Card 3 | KNOB3 (ENC 4) | `engine->knob[2]` |
| Card 4 | KNOB4 (ENC 5) | `engine->knob[3]` |

## Storage

Flash storage, project save/load, presets.
Enabled by `CONFIG_FLASH`.

### Flash component (pick one upstream)

- **Felucca**
- **SLOOP**
- **Melodee**: FBKG format, 384 presets, migration, backup/restore

## Scales

Scale selection, key quantization, tuning. Component within the Audio module.

### Scales component (pick one upstream)

- **Felucca**: 16 scales, white-key QNT
- **Melodee**: 70 scales incl. 54 microtonal, concert pitch 400-480Hz

## Boot

Startup, loader, OTA update mechanism.

### Loader component (pick one upstream)

- **Felucca**: stock DFU
- **SLOOP**: stock DFU
- **Melodee**: M-UPGRADE SysEx OTA, boot protection, safe-recovery
- **modd** (`firmware/boot/boot.c`): three boot-time modes selected by `INIT_WORD`:
  - **OCT+** (`INIT_REQ_BROWSE`): USB disk file browser, flashes app only (`0x4000`..`0x93000`)
  - **OCT-** (`INIT_RSC_MAGIC`): USB disk file browser, flashes recovery (`ota.bin` to `0xE0000`) then app
  - **SysEx** (app-initiated M-UPGRADE step 2): same as Melodee loader

## OTA

Two update paths reach the loader. **SysEx** (the normal path): the running firmware reads the package from the host over USB-MIDI SysEx, stages the update loader in a dedicated flash area (`0xE0000`, 20 KiB), then reboots into it. **USB disk** (key-hold at boot): holding OCT- or OCT+ while powering on enters a file browser that reads a `.fwsc` from a USB flash drive. OCT- writes recovery (`ota.bin` to `0xE0000`) then app; OCT+ writes app only. The first install of a modd loader must go through SysEx; after that OCT- can self-update recovery from USB disk.

SysEx OTA enabled by `CONFIG_OTA`. Depends on `CONFIG_BOOT_MELODEE` and `CONFIG_FLASH`.

### Protocol flow

```mermaid
sequenceDiagram
    participant Host as Host (fm1_install.py)
    participant FW as Running Firmware
    participant Loader as Update Loader

    Host->>FW: HS_QUERY (identity handshake)
    FW-->>Host: FM-1_900 (package identity)
    Host->>FW: UPGRADE (F0 22 24 35 7F F7)
    FW->>FW: ota_session(): read package via SysEx
    loop Check phase (1148 reads typical)
        FW-->>Host: read request (addr, len)
        Host->>FW: response (data)
    end
    FW-->>Host: FINISH_CHECK
    FW->>FW: Stage loader, write UPDATA_PARM, reset
    Note over FW,Loader: Device reboots into loader
    Host->>Loader: UPGRADE
    loop Write phase
        Loader-->>Host: read request
        Host->>Loader: response
    end
    Loader-->>Host: FINISH_WRITE
    Note over Loader: Loader writes firmware, restarts
```

### Source

- Protocol core: `firmware/ports/melodee/ota/ota.c` (Melodee upstream, portable)
- Hardware hooks: `firmware/contracts/modd_ota.h` (flash ops, clock, progress display, commit)
- Wire transport: `firmware/ports/melodee/usb/usb.c` (`ota_wire_send`, `ota_frame_get`, gated by `MELODEE_OTA`)
- Host tool: `firmware/upstream/felucca/tools/fm1_install.py`

## Network

Link-agnostic network stack: lwIP TCP/IP, HTTP client, TLS transport, and the application-layer clients (OTA download, LLM, weather). The stack sits above the link layer — WiFi STA or USB ethernet each register a `netif`; the Network module does not know which is active.

Enabled by `CONFIG_LWIP`. Source in `firmware/src/net/`.

```
Caller (OTA / LLM / Weather)
  → http.c  (http_get / http_post)
    → tls.c (BearSSL, optional)
      → lwIP raw TCP
        → WiFi STA  or  USB ethernet netif
```

### HTTP client

Singleton, callback-driven, no heap. API:

| Function | Purpose |
|----------|---------|
| `http_get(host, path, cb, ctx)` | Start a GET request |
| `http_post(host, path, body, len, cb, ctx)` | Start a POST request |
| `http_set_tls(1)` | Enable TLS for the next request |
| `http_set_port(port)` | Override port (default 80, or 443 when TLS is on) |
| `http_set_auth(header)` | Set Authorization header value |
| `http_busy()` | Returns 1 while a request is in flight |
| `http_download_to_file(host, path, file, cb, ctx)` | Stream response body to a FatFs file (OTA) |

The callback receives `(int status, const uint8_t *body, uint32_t body_len, void *ctx)`. Port and TLS flag reset after each request so callers don't leak state.

Source: `firmware/src/net/http.c`.

### TLS (BearSSL)

Optional transport layer under the HTTP client. Enabled by `CONFIG_TLS` (depends on `CONFIG_LWIP`).

| Property | Value |
|----------|-------|
| Library | BearSSL (MIT, vendored via vendir into `firmware/vendor/bearssl/`) |
| Protocol | TLS 1.2 only |
| Cipher suite | `TLS_ECDHE_ECDSA_WITH_AES_128_GCM_SHA256` (single suite) |
| Key exchange | EC P-256 (`br_ec_prime_i15`) |
| Certificate validation | None — the server's EC public key is extracted from the leaf cert by scanning for the `prime256v1` OID in the raw DER. No trust chain. `.fwsc` packages have their own CRC/signature |
| I/O buffer | Half-duplex mono (`BR_SSL_BUFSIZE_MONO`, ~16 KB) |
| Sessions | Single concurrent session; the entire `tls` struct lives in `.pool_net` (~20.7 KB) |
| Handshake cost | ~560 ms (open toolchain, emulator); ~15 s (JieLi, emulator) |

**Limitations:**

- One TLS connection at a time. A second caller must wait for the first to finish.
- No certificate validation. The firmware trusts any server that completes the handshake.
- No session resumption. Every connection does a full handshake.
- No SNI (Server Name Indication). Works with Cloudflare (which routes by IP), but some hosts require SNI.
- The JieLi toolchain's ~15 s handshake blocks the cooperative scheduler for the duration. The open toolchain is ~25× faster for the EC P-256 math.

Source: `firmware/src/net/tls.c`. Build: `build_bearssl()` in `tools/build/build.py` compiles `firmware/vendor/bearssl/src` into `libbearssl.a`.

### Application clients

| Client | File | Transport | Notes |
|--------|------|-----------|-------|
| OTA HTTP | `firmware/src/net/ota_http.c` | HTTPS | Downloads `index.json` and `.fwsc` from `CONFIG_MODD_REPOSITORY_URL` |
| LLM | `firmware/src/net/llm.c` | HTTPS | POST to OpenRouter (or compatible API), `CONFIG_LLM_API_URL` |
| Weather | `firmware/src/net/weather.c` | HTTP | ip-api.com (geolocation) + Open-Meteo (forecast); plain HTTP, no TLS |

### Kconfig

| Symbol | Purpose |
|--------|---------|
| `CONFIG_LWIP` | lwIP TCP/IP stack |
| `CONFIG_TLS` | BearSSL TLS layer (depends on `CONFIG_LWIP`) |
| `CONFIG_OTA_HTTP` | OTA download over HTTPS (selects `CONFIG_TLS`) |
| `CONFIG_LLM` | LLM client (selects `CONFIG_TLS`) |
| `CONFIG_WEATHER` | Weather client (does not require TLS) |
| `CONFIG_WIFI_LWIP` | WiFi as a lwIP link |
| `CONFIG_USB_NET` | USB CDC-ECM as a lwIP link |

## WiFi

WiFi STA driver, WPA supplicant and the WiFi `netif` for lwIP.

Enabled by `CONFIG_WIFI`. Source in `firmware/src/wifi/`. The WiFi module registers a `netif` with lwIP; when it gets an IP address, `net_on_up()` fires and the Network module's clients (OTA, LLM, weather) become reachable.

| Component | Kconfig | Notes |
|-----------|---------|-------|
| STA driver | `CONFIG_WIFI` | Connects to `CONFIG_WIFI_SSID` / `CONFIG_WIFI_PASS` |
| WPA | `CONFIG_WIFI` | WPA2-PSK |
| Auto-join | `CONFIG_WIFI_DEFAULT_ON` | Connect at boot |
| MIDI over WiFi | `CONFIG_WIFI_MIDI` | RTP-MIDI transport |

## Contracts (adapters)

Thin compatibility headers (`modd_*.h`) that let components from different upstreams plug into modd. Each contract defines the interface (types, vtable, signatures) that both sides conform to.

```mermaid
graph LR
    subgraph "Producers"
        ENG_F["Felucca upstream"]
        ENG_M["Melodee upstream"]
    end
    subgraph "Contract"
        EP["modd_engine.h"]
    end
    subgraph "Consumers"
        AC_F["Felucca Audio Core"]
        AC_M["Melodee Audio Core"]
    end

    ENG_F --> EP
    ENG_M --> EP
    EP --> AC_F
    EP --> AC_M
```

| Contract | Header | Enables |
|----------|--------|---------|
| Audio Core | `modd_audio.h` | Common audio types and voice interface |
| Engine | `modd_engine.h` | Any engine on any audio core |
| Effects | `modd_fx.h` | Swap effects upstreams |
| Sequencer | `modd_seq.h` | Swap sequencer upstreams |
| Storage | `modd_storage.h` | Tagged-blob project format |
| MIDI Routing | `modd_midi.h` | Swap MIDI upstreams (`MODD_USB_MIDI` gates stub) |
| Modulation | `modd_mod.h` | Swap modulation upstreams |
| Page | `modd_page.h` | Page vtable for UI shell dispatch |
| OTA | `modd_ota.h` | Flash ops, clock, progress, commit hooks for `ota.c` |

## Defconfig presets

| Preset | Audio | USB | Engines | UI | Extras | Buildable |
|--------|-------|-----|---------|-----|--------|-----------|
| `modd_core` | Melodee core + FX | yes | FM6, Analog, LoFi, Trio, Noise, Stub | modd | WiFi on at boot, USB network, OTA (HTTPS + SysEx), TLS, LLM, storage, modulation, settings menu, USB disk, REST API, scheduler, debug log | yes (production) |
| `modd_core_emu` | Melodee core + FX | yes | FM6, Analog, LoFi, Trio, Noise, Stub | modd | `modd_core` + emulator hooks, framebuffer, RPC input/audio/mem, weather (fixed location) | emulator only (API tests) |
| `dev_tls_emu` | Melodee core + FX | yes | FM6, Analog, LoFi, Trio, Noise, Stub | modd | `modd_core_emu` + TLS, LLM, OTA HTTP — for HTTPS API tests against a local mock server | emulator only (TLS tests) |
| `felucca` | Melodee core + FX | yes | FM6, Analog, LoFi, Trio, Noise, Stub | Felucca | WiFi + weather, OTA, storage, modulation, settings menu, USB disk, debug log | yes (24 components) |
| `melodee` | Melodee | yes | all Melodee | Felucca (Melodee shell not ported) | -- | not yet |
| `sloop` | SLOOP | yes | Felucca set | Felucca (no SLOOP shell) | -- | not yet |

All presets have `CONFIG_USB=y` so the device is always reflashable over USB.
