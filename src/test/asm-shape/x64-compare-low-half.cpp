/* The low half of a 64-bit number is compared where the number is, not copied to a register of its
 * own first (arch/x64/vir/folds.cpp: x64_vir_copies_bypass).
 *
 * Why: an int argument arrives in a 64-bit register, and Skia's blitters compare each one with a
 * member: a copy more for every compare.  The number is read whole as well, and the compare stays
 * one of 32 bits.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1 -O2
 * FLAGS: -std=c++20
 * MATCH: both: cmpl
 * NO-MATCH: both: cmpq
 * NO-MATCH: both: mov
 */
extern "C" void passed(long);
extern "C" void both(long y, int z)
{
    if (static_cast<int>(y) < z)
        passed(y);
}
