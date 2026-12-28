// scaled-tests: `4 * k < 128` is k < 32, so the walk by 16 bytes is one counter that starts, steps
// and is tested as a constant number of bytes (simdcomp's simdmaxbitsd1).
// ROW: scaled-tests
// STAGE: redundant-extensions
// CHECK-NOT: walk: mul v\d+, 16
// CHECK-NOT: walk: shl
struct four {
    unsigned x[4];
};
unsigned walk(const struct four *p)
{
    unsigned s = 0;
    for (unsigned k = 1; 4 * k < 128; ++k)
        s = s * 3 + p[k].x[0];
    return s;
}
