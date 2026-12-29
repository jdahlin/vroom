/* A pointer as a number and back is the same register, also where the values
 * of both types live on: no copy (x64_vir_copies_bypass).
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * FLAGS: -std=c++20
 * COUNT: _Z6taggedm: mov[lq]\t%\w+, %\w+\n: 0
 */
unsigned long tagged(unsigned long tag)
{
    unsigned long *p = reinterpret_cast<unsigned long *>(tag);
    unsigned long first = p[1];
    return first + p[2] + (tag & 7) + p[3];
}
