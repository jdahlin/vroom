/* A spilled value read once more is read from its slot by the instruction itself, also when that is
 * the last one before a branch: cmpl 8(%rsp), %eax, not a load into a register that nothing
 * reads again (vir/dying-reloads.cpp, arch/x64/codegen/copies.cpp: x64_load_operand_fold_at).
 *
 * Why: the allocator leaves each reloaded value in its register for a later reader, mostly in
 * vain; Skia's aaa_fill_path keeps some twenty values in slots and compared each through a register.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1 -O2
 * FLAGS: -std=c++20
 * MATCH: spilled: cmpl[ \t]\$0, [0-9]*\(%rsp\)
 * MATCH: spilled: cmpl[ \t][0-9]*\(%rsp\), %
 */
extern "C" void step(int *);
extern "C" int value(int);
extern "C" void spilled(int *p, const int *n)
{
    int a = n[0], b = n[1], c = n[2], d = n[3], e = n[4], f = n[5], g = n[6],
        h = n[7];
    do {
        step(p + a);
        step(p + b);
        step(p + c);
        step(p + d);
        step(p + e);
        step(p + f);
        if (g)
            step(p);
        if (value(1) < h)
            step(p + 1);
        step(p + a + b);
        step(p + c + d);
        step(p + e + f);
    } while (*p);
}
