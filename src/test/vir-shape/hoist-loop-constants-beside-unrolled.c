// hoist-loop-constants-again runs behind unroll-counted and the simplifier that cleans up after it:
// in front of them, that simplifier folded `ptradd @table, 0` back into its uses in every loop of
// the function, and the allocator remade the address in each round (boxes.cpp of `vtest speed`:
// 1.8 times clang's cycles instead of 1.3).
// ROW: none
// TARGETS: x64
// STAGE: rotate-loops
// CHECK: sums: ptradd @table, 0
// CHECK-NOT: sums: ptradd @table, v\d+
float table[400];
int sums(const unsigned char *text, int count)
{
    int found = 0;
    for (int i = 0; i < count; i++)
        found = found * 31 + text[i];
    for (int i = 0; i < 400; i++)
        for (int j = 0; j < 400; j++)
            if (table[i] < table[j] && table[j] > 2.0f * table[i])
                found++;
    return found;
}
