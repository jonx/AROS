#!/usr/bin/env python3
# Copyright (C) 2026 John KNIPPER <code@jkn.me>
# Licensed under the AROS Public License (APL) Version 1.1.
"""Host test: the cap of AROSTCP's mbuf pool follows the machine's memory (mb_base_kb(), mb_autosize())."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[5]
src = (root / 'workbench/network/stacks/AROSTCP/bsdsocket/kern/uipc_mbuf.c').read_text('latin-1')


def body(start):
    at = src.index(start)
    return src[at:src.index('\n}\n', at) + 3]


raise_cap = "    if(mbconf.maxmem == MB_MAXMEM_BASE)\n        mbconf.maxmem = mb_base_kb();\n"
assert src.count(raise_cap) == 1 and src.index(raise_cap) > src.index('\nmbinit(void)')
defines = '\n'.join(l for l in src.splitlines()
                    if l.startswith(('#define MB_MEM_DIVISOR', '#define MB_BASE_', '#define MB_STD_MTU')))
program = '''#include <stdio.h>
#include <stdlib.h>
typedef unsigned int ULONG; typedef unsigned long u_long;
#define MEMF_ANY 0
#define D(x)
#define MHLEN 200
#define MB_MAXMEM_BASE 4096
''' + defines + '''
static u_long avail;
static u_long AvailMem(int type) { (void)type; return avail; }
static struct { u_long maxmem, mclbytes; } mbconf = { 4096, 2048 };
''' + body('static ULONG\nmb_base_kb') + body('void\nmb_autosize') + '''
int main(int argc, char **argv)
{
    (void)argc;
    avail = strtoul(argv[1], 0, 0) << 20; mbconf.maxmem = strtoul(argv[2], 0, 0);
''' + raise_cap + '''
    avail /= 2; /* memory taken after the start does not lower the cap */
    mb_autosize(strtoul(argv[3], 0, 0));
    printf("%lu\\n", mbconf.maxmem);
}
'''
# free MB at the start, MBUF_CONF's cap, MTU, expected cap in KB
cases = [(16, 4096, 1500, 4096), (256, 4096, 1500, 4096), (1024, 4096, 1500, 4096), (2048, 4096, 1500, 8192),
         (14000, 4096, 1500, 56000), (64000, 4096, 1500, 65536), (14000, 16384, 1500, 16384),
         (14000, 2048, 1500, 4096), (2048, 4096, 9000, 8192 * 5)]
with tempfile.TemporaryDirectory() as tmp:
    c, exe = Path(tmp, 't.c'), Path(tmp, 't')
    c.write_text(program)
    subprocess.run(['cc', '-Wall', '-Wextra', '-Werror', '-fsanitize=undefined', '-o', exe, c], check=True)
    for *args, want in cases:
        got = int(subprocess.check_output([exe, *map(str, args)]))
        assert got == want, (args, got, want)
print(f'PASS {len(cases)} memory sizes')
