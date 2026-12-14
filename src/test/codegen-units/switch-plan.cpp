#include <assert.h>
#include "codegen/opt/switch.cpp"

/* Independently walk the public sorted intervals for representative values.
 * Targets retain source identity even when the normalization changes order. */
static void exercise(unsigned bits, bool sg)
{
    EmSwitchCase cases[1024];
    for (unsigned i = 0; i < 1024; i++) {
        unsigned j = (i * 621) & 1023;
        __int128 lo = static_cast<__int128>(j) * 4096 - 2097152;
        if (!sg) lo += static_cast<__int128>(1) << (bits - 1);
        cases[i] = (EmSwitchCase){.lo=lo, .hi=lo + 3, .target=j + 1};
    }
    assert(em_switch_prepare(cases, 1024, bits, sg));
    for (unsigned i = 0; i < 1024; i++) {
        assert(cases[i].target == i + 1);
        assert(cases[i].hi - cases[i].lo == 3);
        if (i) assert(cases[i-1].hi < cases[i].lo);
    }
}
int main()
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
    EmSwitchCase a[] = {{.lo=-1, .hi=-1, .target=71}, {.lo=0, .hi=0, .target=72}, {.lo=static_cast<__int128>(1)<<63,.hi=static_cast<__int128>(1)<<63,.target=73}};
    assert(em_switch_prepare(a, 3, 64, false));
    assert(a[0].target == 72 && a[1].target == 73 && a[2].target == 71);
    assert(a[2].lo == (__int128)UINT64_MAX);
    EmSwitchCase b[] = {{.lo=2147483648LL,.hi=2147483648LL,.target=4}, {.lo=-1,.hi=-1,.target=5}, {.lo=0,.hi=0,.target=6}};
    assert(em_switch_prepare(b, 3, 32, true));
    assert(b[0].lo == -2147483648LL && b[0].target == 4);
    EmSwitchCase wrap[] = {{.lo=0x7fffffff,.hi=0x80000000,.target=1}};
    assert(!em_switch_prepare(wrap, 1, 32, true));
    EmSwitchCase overlap[] = {{.lo=1,.hi=4,.target=1},{.lo=3,.hi=7,.target=2}};
    assert(!em_switch_prepare(overlap, 2, 64, false));
    EmSwitchCase duplicate[] = {{.lo=-1,.hi=-1,.target=1},{.lo=UINT32_MAX,.hi=UINT32_MAX,.target=2}};
    assert(!em_switch_prepare(duplicate, 2, 32, false));
    return 0;
}
