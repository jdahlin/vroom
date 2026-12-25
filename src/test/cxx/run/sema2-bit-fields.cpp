/* cxx-run-flags: -std=c++20 -fsema2 */
/* cxx-run-requires: os!=windows */
/* (not on Windows: the expected layouts are the Itanium ABI's; sema2-bit-field-layouts has both) */
/* sema2: [class.bit] bit-fields laid out as the Itanium ABI lays them
   ([abi:class-types]: in the unit of their type, the next unit when one
   would straddle it), read with their sign, assigned and compound-assigned
   with the other bits kept, promoted to int ([conv.prom]/5), with default
   member initializers */
struct Flags {
    unsigned a : 3;
    unsigned b : 5;
    int s : 4;
    unsigned wide : 30;   /* does not fit after 12 bits: the next int unit */
    bool on : 1;
};
static_assert(sizeof(Flags) == 8);
static_assert(alignof(Flags) == 4);
struct Packed {
    char c;
    int x : 8;            /* shares c's int unit: bits 8..15 */
    short y : 4;
};
static_assert(sizeof(Packed) == 4);
struct Defaults {
    int k : 6 = -3;
    unsigned u : 2 = 3;
};
struct Mixed {
    long long big : 40;
    long long rest : 24;
};
static_assert(sizeof(Mixed) == 8);
/* a unit narrower than int with its upper bits set: the low field is
   read from the unit's bits alone */
struct Halves {
    short lo : 4;
    short hi : 12;
};
int check()
{
    Flags f;
    f.a = 9;              /* 9 mod 8 = 1 */
    f.b = 31;
    f.s = -5;
    f.wide = 1000000;
    f.on = true;
    f.b += 2;             /* 33 mod 32 = 1 */
    int sum = f.a + f.b;  /* promoted to int: 2 */
    int r = 0;
    r = r + (f.a - 1) + (f.b - 1) * 2 + (f.s + 5) * 4 + (sum - 2) * 8;
    r = r + (int(f.wide) - 1000000) * 16 + (int(f.on) - 1) * 32;
    Packed p;
    p.c = 7;
    p.x = -1;
    p.y = 5;
    r = r + (p.c - 7) * 64 + (p.x + 1) * 128 + (p.y - 5) * 256;
    Defaults d;
    r = r + (d.k + 3) * 512 + (int(d.u) - 3) * 1024;
    Mixed m;
    m.big = -2;
    m.rest = 77;
    r = r + (int(m.big) + 2) * 2048 + (int(m.rest) - 77) * 4096;
    Halves h;
    h.lo = 5;
    h.hi = -1;
    r = r + (h.lo != 5) + (h.hi != -1) * 2;
    /* [conv.prom]/5: an unsigned bit-field narrower than int is an int */
    int negative = f.a - 2;
    r = r + (negative + 1) * 8192;
    return r != 0; /* (an exit status keeps eight bits) */
}
int main() { return check(); }
