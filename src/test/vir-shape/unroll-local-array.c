// unroll: a loop over a small local array is unrolled even where the vectorizer would take its
// 16 trips: its elements then have constant addresses and promote-again makes them values (no
// slot access is left).
// ROW: unroll
// STAGE: promote-again
// CHECK-NOT: mix: load\S* \$
// CHECK-NOT: mix: store\S* \$
void mix(unsigned out[16], const unsigned in[16])
{
    unsigned x[16];

    for (int i = 0; i < 16; i++)
        x[i] = in[i];
    for (int i = 20; i > 0; i--) {
        x[0] ^= x[1] + x[2];
        x[3] ^= x[0] + x[1];
    }
    for (int i = 0; i < 16; i++)
        out[i] = x[i] + in[i];
}
