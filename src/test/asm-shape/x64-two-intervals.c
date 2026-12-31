/* Two interval tests in a row, as in CPython's PyLong_FromLong: each is one unsigned comparison.  x > 256 says that
 * -MASK <= x, but a jump past that half of the second test leaves neither test one, and the small number's way
 * saved registers for the others.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * FLAGS: -fno-asynchronous-unwind-tables
 * MATCH: from_long: \tjae\t
 * NO-MATCH: from_long: \tj(l|le|g|ge)\t
 */
extern char small_numbers[][32];
void *medium(int x);
void *large(long x);

void *from_long(long x)
{
    if (-5 <= x && x < 257)
        return small_numbers[5 + (int)x];
    if (-0x3fffffffL <= x && x <= 0x3fffffffL)
        return medium((int)x);
    return large(x);
}
