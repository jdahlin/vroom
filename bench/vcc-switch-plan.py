#!/usr/bin/env python3
"""Check shared switch normalization, sorting and bounded table selection."""
import argparse
from pathlib import Path
import subprocess
import tempfile

from hostenv import R, llvm

SOURCE = r'''
#include <assert.h>
#include "codegen/opt/switch.cpp"

/* Independently walk the public sorted intervals for representative values.
 * Targets retain source identity even when the normalization changes order. */
static void exercise(unsigned bits, bool sg)
{
    EmSwitchCase cases[1024];
    for (unsigned i = 0; i < 1024; i++) {
        unsigned j = (i * 621) & 1023;
        __int128 lo = (__int128)j * 4096 - 2097152;
        if (!sg) lo += (__int128)1 << (bits - 1);
        cases[i] = (EmSwitchCase){lo, lo + 3, j + 1};
    }
    assert(em_switch_prepare(cases, 1024, bits, sg));
    for (unsigned i = 0; i < 1024; i++) {
        assert(cases[i].target == i + 1);
        assert(cases[i].hi - cases[i].lo == 3);
        if (i) assert(cases[i-1].hi < cases[i].lo);
    }
}
int main(void)
{
    assert(em_switch_strategy(0, 0, 0, false, true) == EmSwitchLinear);
    assert(em_switch_strategy(7, 0, 10000, false, false) == EmSwitchLinear);
    assert(em_switch_strategy(8, 0, 10000, false, false) == EmSwitchTree);
    assert(em_switch_strategy(4, -2, 2, false, true) == EmSwitchTable);
    assert(em_switch_strategy(8, -2, 2, true, true) == EmSwitchTree);
    assert(em_switch_strategy(8, 0, UINT64_MAX, false, true) == EmSwitchTree);
    assert(em_switch_strategy(8, -((__int128)1<<63), ((__int128)1<<63)-1, false, true) == EmSwitchTree);
    assert(em_switch_strategy(UINT32_MAX, 0, UINT64_MAX, false, true) == EmSwitchTree);
    assert(em_switch_strategy(20000, 0, 65535, false, true) == EmSwitchTable);
    assert(em_switch_strategy(20000, 0, 65536, false, true) == EmSwitchTree);
    for (unsigned bits = 32; bits <= 64; bits += 32)
        for (unsigned sg = 0; sg < 2; sg++) exercise(bits, sg);
    EmSwitchCase a[] = {{-1, -1, 71}, {0, 0, 72}, {(__int128)1<<63,(__int128)1<<63,73}};
    assert(em_switch_prepare(a, 3, 64, false));
    assert(a[0].target == 72 && a[1].target == 73 && a[2].target == 71);
    assert(a[2].lo == (__int128)UINT64_MAX);
    EmSwitchCase b[] = {{2147483648LL,2147483648LL,4}, {-1,-1,5}, {0,0,6}};
    assert(em_switch_prepare(b, 3, 32, true));
    assert(b[0].lo == -2147483648LL && b[0].target == 4);
    EmSwitchCase wrap[] = {{0x7fffffff,0x80000000,1}};
    assert(!em_switch_prepare(wrap, 1, 32, true));
    EmSwitchCase overlap[] = {{1,4,1},{3,7,2}};
    assert(!em_switch_prepare(overlap, 2, 64, false));
    EmSwitchCase duplicate[] = {{-1,-1,1},{UINT32_MAX,UINT32_MAX,2}};
    assert(!em_switch_prepare(duplicate, 2, 32, false));
    return 0;
}
'''



def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--cc', default=llvm('clang'))
    parser.add_argument('--sanitize', action='store_true')
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix='vcc-switch-plan-') as tmp:
        source = Path(tmp) / 'effects.c'
        binary = Path(tmp) / 'effects'
        source.write_text(SOURCE)
        flags = ['-fsanitize=address,undefined', '-fno-omit-frame-pointer'] if args.sanitize else []
        subprocess.run([args.cc, '-x', 'c++', '-std=gnu++23', '-Wno-c++11-narrowing', '-O1', '-g', '-I', str(Path(R) / 'src'), '-I', str(Path(R) / 'src' / 'include'), '-I', str(Path(R) / 'src' / 'include' / 'host-posix'),
                        *flags, str(source), '-o', str(binary)], check=True, timeout=30)
        subprocess.run([str(binary)], check=True, timeout=10)
    print('shared switch planning contracts: PASS')


if __name__ == '__main__':
    main()
