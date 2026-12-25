/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [ext:clang_bit_int]: the widths clang has no _BitInt of, and no atomic
   operation on one */
_BitInt(1) none;
unsigned _BitInt(0) nothing;
_BitInt(9000000) wide;
_BitInt(64) *p;
_BitInt(64) load()
{
    return __atomic_load_n(p, 0);
}
