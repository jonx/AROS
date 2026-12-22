#!/usr/bin/env python3
# Copyright (C) 2026 John KNIPPER <code@jkn.me>
# Licensed under the AROS Public License, version 1.1.
"""gfx.hidd's 32-bit to 32-bit pixel conversion against its general loop.

Builds rom/hidds/gfx/gfx_bitmapconvertpixels.c twice, with and without the
fast loop, and compares both on random formats, sizes and strides. With
--time it also prints how long each takes for a 2400x1400 window on a
10-bit display.
"""
from pathlib import Path
import os
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[4]
SOURCE = (ROOT / "rom/hidds/gfx/gfx_bitmapconvertpixels.c").read_text("latin-1")
FIRST = SOURCE.index("#define SHIFT_PIX(")
LAST = SOURCE.index("static VOID true_to_pal(")
STUB = r'''
#include <stdint.h>
typedef uint32_t ULONG; typedef int32_t LONG; typedef uint16_t UWORD; typedef uint8_t UBYTE;
#define VOID void
typedef ULONG HIDDT_Pixel; typedef void OOP_Class; typedef void OOP_Object;
typedef struct {
    UWORD depth, size, bytes_per_pixel; HIDDT_Pixel red_mask, green_mask, blue_mask, alpha_mask;
    UBYTE red_shift, green_shift, blue_shift, alpha_shift; ULONG flags;
} HIDDT_PixelFormat;
struct pHidd_BitMap_ConvertPixels {
    UBYTE **srcPixels; HIDDT_PixelFormat *srcPixFmt; ULONG srcMod;
    UBYTE **dstBuf; HIDDT_PixelFormat *dstPixFmt; ULONG dstMod; ULONG width, height;
};
#define AROS_BIG_ENDIAN 0
#define AROS_SWAP_BYTES_WORD(x) __builtin_bswap16(x)
#define vHidd_PixFmt_SwapPixelBytes_Flag 2
#define D(x)
#define bug(...)
'''
TEST = r'''
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
void fast(struct pHidd_BitMap_ConvertPixels *);
void general(struct pHidd_BitMap_ConvertPixels *);
static unsigned state = 0x62472891;
static unsigned next(void) { state ^= state << 13; state ^= state >> 17; state ^= state << 5; return state; }
/* four channels of 0 to 12 bits at random places that do not overlap */
static HIDDT_PixelFormat format(void) {
    HIDDT_PixelFormat f = { 32, 32, 4 }; unsigned pos = 0, start = next() % 4;
    for (unsigned i = 0; i < 4; i++) {
        unsigned bits = next() % 13, gap = next() % 3, which = (start + i) % 4; HIDDT_Pixel mask; UBYTE shift;
        if (which == 0 && next() % 2) bits = 0;                 /* often no alpha */
        if (pos + gap + bits > 32) bits = 0;
        mask = bits ? ((1U << bits) - 1) << (pos + gap) : 0;
        shift = bits ? 32 - (pos + gap + bits) : next() % 32;   /* no channel: the shift is noise */
        pos += gap + bits;
        switch (which) {
        case 0: f.alpha_mask = mask; f.alpha_shift = shift; break;
        case 1: f.red_mask = mask; f.red_shift = shift; break;
        case 2: f.green_mask = mask; f.green_shift = shift; break;
        default: f.blue_mask = mask; f.blue_shift = shift; break;
        }
    }
    return f;
}
static double run(void (*convert)(struct pHidd_BitMap_ConvertPixels *), struct pHidd_BitMap_ConvertPixels m) {
    struct timespec a, b; UBYTE *s = *m.srcPixels, *d = *m.dstBuf;
    m.srcPixels = &s; m.dstBuf = &d;
    clock_gettime(CLOCK_MONOTONIC, &a); convert(&m); clock_gettime(CLOCK_MONOTONIC, &b);
    assert(s == *m.srcPixels + 0 && d != NULL);
    return (b.tv_sec - a.tv_sec) * 1e3 + (b.tv_nsec - a.tv_nsec) / 1e6;
}
int main(int argc, char **argv) {
    static UBYTE src[70 * 4 * 20], one[80 * 4 * 20], two[80 * 4 * 20]; unsigned cases;
    for (cases = 0; cases < 200000; cases++) {
        HIDDT_PixelFormat a = format(), b = format(); UBYTE *s1 = src, *s2 = src, *d1 = one, *d2 = two;
        struct pHidd_BitMap_ConvertPixels m = { &s1, &a, 0, &d1, &b, 0, next() % 65, next() % 9 };
        m.srcMod = (m.width + next() % 5) * 4; m.dstMod = (m.width + next() % 5) * 4;
        if (cases % 64 == 0) for (unsigned i = 0; i < sizeof src; i++) src[i] = next();
        memset(one, 0xa7, sizeof one); memset(two, 0xa7, sizeof two);
        fast(&m); m.srcPixels = &s2; m.dstBuf = &d2; general(&m);
        assert(!memcmp(one, two, sizeof one));                  /* also what lies between and after the rows */
        assert(s1 == s2 && d1 - one == d2 - two);
    }
    if (argc > 1) {
        HIDDT_PixelFormat a = { 24, 32, 4, 0xff0000, 0xff00, 0xff, 0, 8, 16, 24, 0 };
        HIDDT_PixelFormat b = { 30, 32, 4, 0x3ff00000, 0xffc00, 0x3ff, 0, 2, 12, 22, 0 };
        UBYTE *s = malloc(2400 * 1400 * 4), *d = malloc(2560 * 1600 * 4);
        struct pHidd_BitMap_ConvertPixels m = { &s, &a, 2400 * 4, &d, &b, 2560 * 4, 2400, 1400 };
        memset(s, 0x5a, 2400 * 1400 * 4); memset(d, 1, 2560 * 1600 * 4);
        UBYTE *s0 = s, *d0 = d; double f = 1e9, g = 1e9;
        for (int i = 0; i < 9; i++) {
            struct timespec x, y; s = s0; d = d0;
            clock_gettime(CLOCK_MONOTONIC, &x); fast(&m); clock_gettime(CLOCK_MONOTONIC, &y);
            double t = (y.tv_sec - x.tv_sec) * 1e3 + (y.tv_nsec - x.tv_nsec) / 1e6; if (t < f) f = t;
            s = s0; d = d0;
            clock_gettime(CLOCK_MONOTONIC, &x); general(&m); clock_gettime(CLOCK_MONOTONIC, &y);
            t = (y.tv_sec - x.tv_sec) * 1e3 + (y.tv_nsec - x.tv_nsec) / 1e6; if (t < g) g = t;
        }
        printf("2400x1400 to 10 bits per colour: fast %.2f ms, general %.2f ms\n", f, g);
    }
    printf("convert32: PASS, %u random conversions equal\n", cases);
    return 0;
}
'''
TEST = TEST.replace(TEST[TEST.index("static double run("):TEST.index("int main(")], "")

with tempfile.TemporaryDirectory(prefix="aros-convert32.") as temporary:
    work = Path(temporary)
    body = SOURCE[FIRST:LAST]
    assert body.count("!defined(__mc68000)") == 2
    (work / "fast.c").write_text(STUB + body + "void fast(struct pHidd_BitMap_ConvertPixels *m) { true_to_true(0, 0, m); }\n")
    (work / "general.c").write_text(STUB + body.replace("!defined(__mc68000)", "0") +
                                    "void general(struct pHidd_BitMap_ConvertPixels *m) { true_to_true(0, 0, m); }\n")
    (work / "test.c").write_text(STUB + TEST)
    clang = os.environ.get("CC", "clang")
    warn = ["-std=gnu11", "-Wall", "-Wextra", "-Wno-unused-parameter", "-Wno-unused-macros", "-Wno-sign-compare", "-Wno-empty-body",
            "-Wno-missing-field-initializers", "-Wno-extra-semi"]
    for name, flags in (("checked", ["-O1", "-fsanitize=undefined", "-fno-sanitize-recover=undefined"]), ("plain", ["-O2"])):
        subprocess.run([clang, *warn, *flags, "-o", str(work / name), *(str(work / f) for f in ("fast.c", "general.c", "test.c"))],
                       check=True)
        subprocess.run([str(work / name), *(["time"] if name == "plain" and "--time" in sys.argv else [])], check=True)
