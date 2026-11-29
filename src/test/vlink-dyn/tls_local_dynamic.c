/* Local-dynamic TLS (R_X86_64_TLSLD and DTPOFF32): an executable's linker
 * rewrites the __tls_get_addr call to a read of the thread pointer. */
#include <stdio.h>

__attribute__((tls_model("local-dynamic"))) static __thread int first = 3;
__attribute__((tls_model("local-dynamic"))) static __thread long second = 40;

__attribute__((noinline)) static long both(void)
{
    first += 1;
    second += 2;
    return first + second;
}

int main(void)
{
    printf("%ld %ld\n", both(), both());
    return 0;
}
