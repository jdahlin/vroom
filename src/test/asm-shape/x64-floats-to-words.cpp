/* Floats to 16-bit integers, eight at a time: vcvttps2dq and one pack.
 * Why: Skia's stages of 16 lanes round two vectors of floats to words at their end.  A cast that
 * does not fit is undefined, so the pack needs no mask in front of it; the two halves are one pack
 * of both and a vpermq, not two packs, two vpermq, two extracts and an insert.
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1
 * FLAGS: -mavx2
 * MATCH: joined: vpackusdw
 * MATCH: joined: vpermq\s+\$216
 * NO-MATCH: joined: vpand|vextract|vinsert|vpermq\s+\$8,
 * MATCH: joined_signed: vpackssdw
 * MATCH: joined_signed: vpermq\s+\$216
 * NO-MATCH: joined_signed: vpand|vextract|vinsert
 * MATCH: one: vpackusdw
 * NO-MATCH: one: vpand|vextract
 * MATCH: from_dwords: vpand
 * MATCH: from_dwords: vpermq\s+\$216
 * NO-MATCH: from_dwords: vextract|vinsert
 * MATCH: half_read_again: vpermq\s+\$8,
 */
typedef float Floats __attribute__((vector_size(32)));
typedef unsigned Dwords __attribute__((vector_size(32)));
typedef unsigned short Words __attribute__((vector_size(16)));
typedef short Signed __attribute__((vector_size(16)));
typedef unsigned short AllWords __attribute__((vector_size(32)));
typedef short AllSigned __attribute__((vector_size(32)));

extern "C" AllWords joined(Floats a, Floats b)
{
    return __builtin_shufflevector(__builtin_convertvector(a, Words),
                                   __builtin_convertvector(b, Words), 0, 1, 2,
                                   3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15);
}

extern "C" AllSigned joined_signed(Floats a, Floats b)
{
    return __builtin_shufflevector(__builtin_convertvector(a, Signed),
                                   __builtin_convertvector(b, Signed), 0, 1, 2,
                                   3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15);
}

extern "C" Words one(Floats a)
{
    return __builtin_convertvector(a, Words);
}

/* (dwords are cut off: the mask stays) */
extern "C" AllWords from_dwords(Dwords a, Dwords b)
{
    return __builtin_shufflevector(__builtin_convertvector(a, Words),
                                   __builtin_convertvector(b, Words), 0, 1, 2,
                                   3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15);
}

/* (one half is read elsewhere too: it is made as before) */
extern "C" AllWords half_read_again(Floats a, Floats b, Words *out)
{
    Words low = __builtin_convertvector(a, Words);
    *out = low;
    return __builtin_shufflevector(low, __builtin_convertvector(b, Words), 0, 1,
                                   2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14,
                                   15);
}
