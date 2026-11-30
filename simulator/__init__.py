# simulator — host-side build of firmware C modules via cffi.
#
# Compiles the exact C code from firmware/src/net/{llm,http}.c into a
# shared library at first import.  Every function runs the same bytes
# the firmware would produce on the MCU.
#
# Usage:
#   from simulator.net import llm
#   body = llm.build_request("hello", max_tokens=256)
#   hdrs = llm.build_headers("POST", "openrouter.ai", "/api/v1/chat/completions",
#                            auth="Bearer sk-...", body_len=len(body))
