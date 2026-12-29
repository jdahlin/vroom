/* A switch that chooses among numbers that no register holds loads them from a table, and one whose
 * selector inlining made a constant is no switch.
 *
 * Why: V8 asks an ElementsKind for its element's size, in small inline functions.  Each was a jump table and a
 * block for each kind (the C++ front end's; C's switches had a table of values already), and with a constant kind it
 * was that too, `movl $27, %r10d; cmpl $42, %r10d; ja`: no pass folded a switch.  elements.cc had 18,000
 * instructions of it.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * MATCH: size: leaq\t\.Lswitch\.values
 * MATCH: size: movl\t\(%r\w+,%r\w+,4\), %eax
 * NO-MATCH: size: jmpq?\t\*
 * no compare where every value has a case, and one address for a table that a function has twice
 * WITHOUT: small: cmpl
 * COUNT: twice: \.Lswitch\.values\.\d+\(: 2
 * WITHOUT: known: cmpl
 * MATCH: known: movl\t\$123456, %eax
 * WITHOUT: aligned: ud2
 * WITHOUT: aligned: andq
 */
static inline int size_of(int kind)
{
    switch (kind) {
    case 1: return 24;
    case 2: return 1000;
    case 3: return 77777;
    case 4: return 5;
    case 5: return 123456;
    case 6: return 9;
    case 7: return 40000;
    }
    return 0;
}
static inline bool is_aligned(const char *p, unsigned long alignment)
{
    return ((unsigned long)p & (alignment - 1)) == 0;
}
extern "C" {
int size(int kind) { return size_of(kind); }
int small(int kind)
{
    switch (kind) {
    case 0: return 5;
    case 1: return -3;
    case 2: return 100;
    case 3: return -128;
    case 4: return 7;
    case 5: return 127;
    case 6: return 0;
    case 7: return 12;
    case 8: return 9;
    }
    __builtin_unreachable();
}
int twice(int a, int b) { return size_of(a) * size_of(b); }
int known() { return size_of(5); }
char aligned(const char *p)
{
    if (!is_aligned(p, sizeof *p))
        __builtin_trap();
    return *p;
}
}
