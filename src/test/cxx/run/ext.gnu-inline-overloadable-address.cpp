//% skip when=os:darwin why=its assembler names lack Mach-O's underscore
// [ext:gnu_attributes] glibc's _FORTIFY_SOURCE wrappers under clang (read,
// memset, ...): an extern inline gnu_inline overloadable redeclaration of a
// C library function with a pass_object_size parameter, calling the library
// through an asm-label alias.  It is never emitted: its address is the
// library's.  vcc gave it a local symbol (the rule for glibc's static fortify
// printf), emitted it where its address was taken (PartitionAlloc's
// WrapEINTR(read)), and the alias call bound to that local copy: V8's d8
// recursed until the stack ended.
typedef __SIZE_TYPE__ size_t;
extern "C" void *memset(void *, int, size_t);
extern "C" void *memset_alias(void *, int, size_t) __asm__("memset");
extern "C" __inline __attribute__((__always_inline__))
__attribute__((__gnu_inline__)) __attribute__((__overloadable__)) void *
memset(void *const __attribute__((__pass_object_size__(0))) to, int c,
       size_t n)
{
    return memset_alias(to, c, n);
}
template <class Fn> auto wrap(Fn fn)
{
    return [fn](void *to, int c, size_t n) { return fn(to, c, n); };
}
int main()
{
    char b[8] = {};
    if (wrap(memset)(b, 'x', 2) != b || b[0] != 'x' || b[1] != 'x' || b[2])
        return 1;
    void *(*p)(void *, int, size_t) = memset;
    if (p(b + 2, 'y', 3) != b + 2 || b[2] != 'y' || b[4] != 'y' || b[5])
        return 2;
    return memset(b, 0, 8) != b || b[0];
}
