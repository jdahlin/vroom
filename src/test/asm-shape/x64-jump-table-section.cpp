/* A jump table is read-only data, not code: in .rodata, or in a section named by the function where
 * it has one of its own, in the function's COMDAT group.
 *
 * Why: what decodes .text (BOLT, objtool) read the tables there as instructions; BOLT gave up on the
 * functions of LLVM's merge-fdata that have one, and the table's cache lines were code's.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1
 * NO-MATCH: plain: jmpq\t\*%r10\n[^\n]*:\n\t\.long
 * MATCH: plain: \t\.pushsection\t\.rodata,"a",@progbits\n\t\.p2align\t2
 * MATCH: _Z6linkedi: \t\.pushsection\t\.rodata\._Z6linkedi,"aG",@progbits,_Z6linkedi,comdat\n\t\.p2align\t2
 */
int one(int);
int two(int);
extern "C" int plain(int x)
{
    switch (x) {
    case 0: return one(1);
    case 1: return two(2);
    case 2: return one(5);
    case 3: return two(7);
    case 4: return one(9);
    case 5: return two(1);
    case 6: return two(99);
    }
    return 0;
}
inline int linked(int x)
{
    switch (x) {
    case 0: return two(1);
    case 1: return one(2);
    case 2: return two(5);
    case 3: return one(7);
    case 4: return two(9);
    case 5: return one(1);
    case 6: return one(99);
    }
    return 0;
}
int (*use)(int) = linked;
