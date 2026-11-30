# cffi build script: compiles BearSSL + firmware tls.c into a shared library.
#
# Step 1: compile BearSSL (169 files) into a static lib with cc
# Step 2: cffi compiles the tls shim and links against it
#
# Run once:  python simulator/net/_tls_build.py
# Then import the _tls_cffi module

import glob
import os
import subprocess
import sys
from pathlib import Path

import cffi

PROJECT_ROOT = Path(__file__).resolve().parent.parent.parent
BEARSSL_INC = PROJECT_ROOT / "firmware" / "vendor" / "bearssl" / "inc"
BEARSSL_SRC = PROJECT_ROOT / "firmware" / "vendor" / "bearssl" / "src"
TLS_C = PROJECT_ROOT / "firmware" / "src" / "net" / "tls.c"
BUILD_DIR = PROJECT_ROOT / "simulator" / "net" / "_build"
LIB_PATH = BUILD_DIR / "libbearssl.a"


def _build_bearssl():
    """Compile BearSSL into a static library."""
    if LIB_PATH.exists():
        return  # cached

    BUILD_DIR.mkdir(parents=True, exist_ok=True)
    obj_dir = BUILD_DIR / "obj"
    obj_dir.mkdir(exist_ok=True)

    # same exclusions as tools/build/build.py: obsolete types behind #if 0
    skip = {'ec_prime_i31_secp256r1', 'ec_prime_i31_secp384r1', 'ec_prime_i31_secp521r1'}
    sources = sorted(
        s for s in glob.glob(str(BEARSSL_SRC / "**" / "*.c"), recursive=True)
        if Path(s).stem not in skip
    )
    objects = []

    for src in sources:
        name = Path(src).stem + ".o"
        obj = obj_dir / name
        objects.append(str(obj))
        if obj.exists():
            continue
        subprocess.check_call([
            "cc", "-fPIC", "-O2", "-w",
            f"-I{BEARSSL_INC}",
            f"-I{BEARSSL_SRC}",
            "-c", src,
            "-o", str(obj),
        ])

    # archive into static lib
    subprocess.check_call(["ar", "rcs", str(LIB_PATH)] + objects)
    print(f"Built {LIB_PATH} ({len(objects)} objects)")


# Build BearSSL first
_build_bearssl()

# Now set up cffi
ffi = cffi.FFI()

ffi.cdef("""
    int      sim_tls_start(const char *host);
    void     sim_tls_feed(const uint8_t *data, uint32_t len);
    uint32_t sim_tls_get_output(uint8_t *out, uint32_t out_max);
    uint32_t sim_tls_output_pending(void);
    int      sim_tls_is_ready(void);
    int      sim_tls_write(const uint8_t *data, uint32_t len);
    uint32_t sim_tls_read(uint8_t *out, uint32_t out_max);
    int      sim_tls_state(void);
    void     sim_tls_poll(void);
    void     sim_tls_close(void);
""")

ffi.set_source(
    "_tls_cffi",
    r"""
#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include <time.h>

/* ---- lwIP type stubs ---------------------------------------------------- */

typedef int8_t err_t;
#define ERR_OK 0
#define TCP_WRITE_FLAG_COPY 1

struct tcp_pcb { int dummy; };
static struct tcp_pcb sim_pcb;
static err_t tcp_output(struct tcp_pcb *pcb) { (void)pcb; return ERR_OK; }

/* ---- TCP output capture ------------------------------------------------- */

#define SIM_TCP_OUT_SIZE 65536
static uint8_t sim_tcp_out[SIM_TCP_OUT_SIZE];
static uint32_t sim_tcp_out_len = 0;

static err_t tcp_write(struct tcp_pcb *pcb, const void *data,
                       uint16_t len, uint8_t flags)
{
    (void)pcb; (void)flags;
    if (sim_tcp_out_len + len <= SIM_TCP_OUT_SIZE) {
        memcpy(sim_tcp_out + sim_tcp_out_len, data, len);
        sim_tcp_out_len += len;
    }
    return ERR_OK;
}

static uint16_t tcp_sndbuf(struct tcp_pcb *pcb)
{
    (void)pcb;
    uint32_t f = SIM_TCP_OUT_SIZE - sim_tcp_out_len;
    return f > 0xFFFF ? 0xFFFF : (uint16_t)f;
}

/* ---- Decrypted application data capture --------------------------------- */

#define SIM_APP_SIZE 65536
static uint8_t sim_app_buf[SIM_APP_SIZE];
static uint32_t sim_app_len = 0;
static uint8_t sim_handshake_done = 0;

/* ---- modd stubs --------------------------------------------------------- */

static uint32_t fm1_ms = 0;

static void modd_log(const char *msg) {
    fprintf(stderr, "[tls-sim] %%s\n", msg);
}
static void modd_log_int(const char *msg, int32_t val) {
    fprintf(stderr, "[tls-sim] %%s%%d\n", msg, (int)val);
}

/* ---- include the firmware's tls.c (unchanged) --------------------------- */

#define CONFIG_TLS 1
#include "%s"

/* ---- TLS callbacks for simulator ---------------------------------------- */

static void sim_on_ready(void *arg)  { (void)arg; sim_handshake_done = 1; }
static void sim_on_data(const uint8_t *data, uint32_t len, void *arg) {
    (void)arg;
    if (sim_app_len + len <= SIM_APP_SIZE) {
        memcpy(sim_app_buf + sim_app_len, data, len);
        sim_app_len += len;
    }
}
static void sim_on_error(void *arg) {
    (void)arg;
    fprintf(stderr, "[tls-sim] ERROR callback\n");
}

/* ---- exported simulator API --------------------------------------------- */

int sim_tls_start(const char *host)
{
    sim_tcp_out_len = 0;
    sim_app_len = 0;
    sim_handshake_done = 0;
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    fm1_ms = (uint32_t)(ts.tv_sec * 1000 + ts.tv_nsec / 1000000);
    return tls_start(&sim_pcb, host,
                     sim_on_ready, sim_on_data, sim_on_error, 0);
}

void sim_tls_feed(const uint8_t *data, uint32_t len)
{
    tls_push(data, len);
    tls_poll();
}

uint32_t sim_tls_get_output(uint8_t *out, uint32_t out_max)
{
    uint32_t n = sim_tcp_out_len;
    if (n > out_max) n = out_max;
    if (n > 0) {
        memcpy(out, sim_tcp_out, n);
        if (n < sim_tcp_out_len)
            memmove(sim_tcp_out, sim_tcp_out + n, sim_tcp_out_len - n);
        sim_tcp_out_len -= n;
    }
    return n;
}

uint32_t sim_tls_output_pending(void) { return sim_tcp_out_len; }
int sim_tls_is_ready(void) { return sim_handshake_done; }

int sim_tls_write(const uint8_t *data, uint32_t len)
{
    return tls_write(data, len);
}

uint32_t sim_tls_read(uint8_t *out, uint32_t out_max)
{
    uint32_t n = sim_app_len;
    if (n > out_max) n = out_max;
    if (n > 0) {
        memcpy(out, sim_app_buf, n);
        if (n < sim_app_len)
            memmove(sim_app_buf, sim_app_buf + n, sim_app_len - n);
        sim_app_len -= n;
    }
    return n;
}

int sim_tls_state(void)  { return (int)tls.state; }
void sim_tls_poll(void)  { tls_poll(); }
void sim_tls_close(void) { tls_close(); }
""" % str(TLS_C),
    include_dirs=[str(BEARSSL_INC), str(BEARSSL_SRC)],
    extra_objects=[str(LIB_PATH)],
    extra_compile_args=["-O2", "-w"],
)

if __name__ == "__main__":
    ffi.compile(tmpdir=str(Path(__file__).resolve().parent), verbose=True)
