/* __has_attribute and __has_c_attribute answer for every attribute clang
 * knows, also those no system header asks for. */
#include <stdio.h>

int main(void)
{
#if !__has_attribute(abi_tag) || !__has_attribute(acquired_after) ||           \
    !__has_attribute(__acquire_handle__) || !__has_attribute(noinline)
    puts("GNU");
#endif
#if !__has_c_attribute(clang::always_inline) ||                                \
    !__has_c_attribute(__gnu__::__noinline__) ||                               \
    !__has_c_attribute(_Clang::__annotate__)
    puts("scoped");
#endif
#if __has_attribute(no_such_name) || __has_c_attribute(gnu::no_such_name)
    puts("unknown");
#endif
    puts("done");
    return 0;
}
