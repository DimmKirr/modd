# Simulator

Host-side build of firmware C modules via Python cffi.

Compiles the exact C code from `firmware/src/net/` into a shared library
at first import, so higher-abstraction functions (HTTP request building,
LLM client serialization) can be tested with pytest
on the host — no hardware, no emulator, no flashing.

## Why

The firmware runs on a bare-metal MCU with no OS and no standard library.
Testing C functions that build HTTP requests or serialize JSON normally
requires a full firmware build, an emulator boot and a REST API round-trip.
The cffi bridge bypasses all of that: it compiles the same `.c` file the
firmware uses into a native shared library and exposes its functions to
Python directly. A pytest run takes seconds instead of minutes, catches
regressions in the serialization logic immediately, and runs in CI without
the cross-compiler or the emulator.

## Usage

```python
from simulator.net import llm

body = llm.build_request("hello", max_tokens=256)
```

Build artifacts (`_build/`, `*_cffi.c`, `*_cffi.o`, `*_cffi*.so`) are
gitignored and regenerated on first import.
