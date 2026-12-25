// -O1: the zero-extended index of an invariant load address moves out of the loop with its
// width: the move cleared the no-overflow flags of every moved instruction, and an extension's
// flags are its width (ext.4u became ext.1u: the address read the index's low byte).
// Why: vcc compiled by itself at -O1 read the wrong record in x64_vir_stack_object_size
// (PR 1397: the MSVC job's allocation-check failures).
// ROW: hoist-loop-addresses
// LEVEL: -O1
// STAGE: hoist-loop-addresses
// FLAGS: -fno-hoist-loop-values
// CHECK: header: ext.4u v\d+
// CHECK-NEXT: header: mul v\d+, 4
// CHECK-NEXT: header: ptradd v\d+, v\d+
// CHECK-NEXT: header: br b1
unsigned header(const unsigned *e, unsigned sig, unsigned n)
{
    unsigned s = 0;

    for (unsigned k = 0; k < n; k++)
        s += (e[sig] & 0xffff) + e[sig + 3 + 2 * k];
    return s;
}
