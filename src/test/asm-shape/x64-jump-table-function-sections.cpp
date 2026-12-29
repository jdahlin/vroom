/* -ffunction-sections: the jump table is in .rodata.NAME, which --gc-sections drops with the function.
 *
 * Why: what decodes .text (BOLT, objtool) read the tables there as instructions; BOLT gave up on the
 * functions of LLVM's merge-fdata that have one, and the table's cache lines were code's.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1
 * FLAGS: -ffunction-sections
 * MATCH: plain: \t\.pushsection\t\.rodata\.plain,"a",@progbits\n\t\.p2align\t2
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
