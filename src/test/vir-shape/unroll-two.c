// unroll-two: a small vector loop of an even constant trip count runs its body
// twice a round: two vector additions between one compare and branch.
// (vtest suite vir-equiv runs the function before and after the pass: this is
// the source that has the pass change something.)
// ROW: unroll-two
// TARGETS: x64
// AFTER: unroll-two
// COUNT: add192: i32x4 = add : 2
typedef int v4si __attribute__((vector_size(16)));
void add192(v4si *restrict out, const v4si *restrict a, const v4si *restrict b)
{
    for (unsigned i = 0; i < 192; i++)
        out[i] = a[i] + b[i];
}
