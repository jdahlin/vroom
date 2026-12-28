/* cxx-run-requires: cpu=x86_64, os!=windows */
/* [ext:gnu_attributes]: <immintrin.h>'s crc32 functions have the target
   feature crc32 alone, which sse4.2 implies; a function with either calls
   them */
#include <immintrin.h>

__attribute__((target("sse4.2"))) unsigned of_word(unsigned c, unsigned v)
{
    return _mm_crc32_u32(c, v);
}
__attribute__((target("crc32"))) unsigned long long
of_quad(unsigned long long c, unsigned long long v)
{
    return __builtin_ia32_crc32di(c, v);
}

int main()
{
    if (!__builtin_cpu_supports("sse4.2"))
        return 0;
    if (of_word(0xffffffff, 0) != 0xb798b438)
        return 1;
    if (of_quad(0xffffffff, 0) != 0x73d74d75)
        return 2;
    return 0;
}
