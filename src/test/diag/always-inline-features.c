/* diag-mode: -c */ /* diag-flags: -O2 --target=x86_64-linux-gnu */
/* [impl.clang]: an always_inline function of more of x86's features than its caller, once per call */
static inline __attribute__((always_inline, target("sse4.2"))) unsigned
checksum(unsigned x)
{
    return __builtin_ia32_crc32qi(x, 5);
}
unsigned caller(unsigned x)
{
    return checksum(x);
}
