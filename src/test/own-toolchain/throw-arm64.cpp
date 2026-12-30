//% requires arch=aarch64
//% flags -mbranch-protection=pac-ret+bti
/* An exception through a function that has changed every preserved register, its return address
   signed: the handler's x19 to x28 and d8 to d15 are back. */
extern "C" void spoils(void (*callback)());
asm(".text\n.type spoils, %function\nspoils:\n.cfi_startproc\n"
    "hint #25\n.cfi_negate_ra_state\n"
    "stp x29, x30, [sp, #-160]!\n.cfi_def_cfa_offset 160\n.cfi_offset 29, -160\n.cfi_offset 30, -152\n"
    "stp x19, x20, [sp, #16]\n.cfi_offset 19, -144\n.cfi_offset 20, -136\n"
    "stp x21, x22, [sp, #32]\n.cfi_offset 21, -128\n.cfi_offset 22, -120\n"
    "stp x23, x24, [sp, #48]\n.cfi_offset 23, -112\n.cfi_offset 24, -104\n"
    "stp x25, x26, [sp, #64]\n.cfi_offset 25, -96\n.cfi_offset 26, -88\n"
    "stp x27, x28, [sp, #80]\n.cfi_offset 27, -80\n.cfi_offset 28, -72\n"
    "stp d8, d9, [sp, #96]\n.cfi_offset 72, -64\n.cfi_offset 73, -56\n"
    "stp d10, d11, [sp, #112]\n.cfi_offset 74, -48\n.cfi_offset 75, -40\n"
    "stp d12, d13, [sp, #128]\n.cfi_offset 76, -32\n.cfi_offset 77, -24\n"
    "stp d14, d15, [sp, #144]\n.cfi_offset 78, -16\n.cfi_offset 79, -8\n"
    "mov x19, #0\nmov x20, #0\nmov x21, #0\nmov x22, #0\nmov x23, #0\n"
    "mov x24, #0\nmov x25, #0\nmov x26, #0\nmov x27, #0\nmov x28, #0\n"
    "fmov d8, xzr\nfmov d9, xzr\nfmov d10, xzr\nfmov d11, xzr\n"
    "fmov d12, xzr\nfmov d13, xzr\nfmov d14, xzr\nfmov d15, xzr\n"
    "blr x0\nbrk #1\n.cfi_endproc\n.size spoils, . - spoils\n");

static void throws()
{
    throw 7;
}

__attribute__((noinline)) static long through(volatile long *in, volatile double *real)
{
    long a = in[0], b = in[1], c = in[2], d = in[3], e = in[4];
    long f = in[5], g = in[6], h = in[7], i = in[8], j = in[9];
    double p = real[0], q = real[1], r = real[2], s = real[3];
    double t = real[4], u = real[5], v = real[6], w = real[7];
    int caught = 0;
    try {
        spoils(throws);
    } catch (int value) {
        caught = value;
    }
    long whole = a + 2 * b + 3 * c + 4 * d + 5 * e + 6 * f + 7 * g + 8 * h + 9 * i + 10 * j;
    double part = p + 2 * q + 3 * r + 4 * s + 5 * t + 6 * u + 7 * v + 8 * w;
    return caught * 10000 + whole + static_cast<long>(part);
}

int main()
{
    volatile long whole[10] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10};
    volatile double real[8] = {1, 2, 3, 4, 5, 6, 7, 8};
    /* (the squares' sums: 385 and 204) */
    return through(whole, real) == 70000 + 385 + 204 ? 0 : 1;
}
