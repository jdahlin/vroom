// [ext:clang_builtin_functions] __builtin_object_size's kind as a constant
// expression (glibc's __bos: __USE_FORTIFY_LEVEL > 1), of a pointer whose
// object is not known: kind 0 and 1 give the maximum, kind 2 and 3 the
// minimum (0).  The expression keeps its conversions and unsigned ordering
// ([conv.integral], [expr.arith.conv]/1).
__attribute__((noinline)) unsigned long minimum(char *p)
{
    return __builtin_object_size(p, 1 + (3 > 1));
}

__attribute__((noinline)) unsigned long maximum(char *p)
{
    return __builtin_object_size(p, 1 > 3);
}

// (unsigned char)258 == 2: the cast truncates, so the kind is 2
__attribute__((noinline)) unsigned long truncated(char *p)
{
    return __builtin_object_size(p, 1 + ((unsigned char)258 == 2));
}

// 0ULL < ~0ULL is true unsigned: the kind is 2
__attribute__((noinline)) unsigned long unsigned_order(char *p)
{
    return __builtin_object_size(p, 1 + (0ULL < 18446744073709551615ULL));
}

int main(int argc, char **)
{
    char buffer[8];
    char *p = buffer + argc;
    return (minimum(p) != 0) + 2 * (maximum(p) != ~0UL) +
           4 * (truncated(p) != 0) + 8 * (unsigned_order(p) != 0);
}
