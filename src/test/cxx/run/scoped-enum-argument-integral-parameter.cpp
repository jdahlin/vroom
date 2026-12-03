/* A scoped enumeration template argument for an integral non-type
   parameter is no converted constant expression ([expr.const]/10): that
   overload fails to substitute and the one with the enumeration parameter
   is chosen (LLVM's support::endian::read<value_type, E>). */
#include <stdio.h>

enum class order { little, big };

template <typename T, unsigned long align = 1> T read(const void *, order o)
{
    return static_cast<T>(10 + static_cast<int>(o));
}
template <typename T, order o, unsigned long align = 1> T read(const void *p)
{
    return read<T, align>(p, o) + 100;
}

int main()
{
    int x = 0;
    printf("%d %d\n", read<int, order::big>(&x), read<int, 4>(&x, order::little));
    return 0;
}
