/* record-of-one-c.c: the C half of record-of-one.cpp. */
#include "record-of-one.h"

int seen;
int twice(int x)
{
    return 2 * x;
}
struct Int int_echo(int before, struct Int given, int after)
{
    seen = before * 100 + after;
    return given;
}
struct Char char_echo(int before, struct Char given, int after)
{
    seen = before * 100 + after;
    return given;
}
struct Short short_echo(int before, struct Short given, int after)
{
    seen = before * 100 + after;
    return given;
}
struct Flag flag_echo(int before, struct Flag given, int after)
{
    seen = before * 100 + after;
    return given;
}
struct Pointer pointer_echo(int before, struct Pointer given, int after)
{
    seen = before * 100 + after;
    return given;
}
struct IntArray intarray_echo(int before, struct IntArray given, int after)
{
    seen = before * 100 + after;
    return given;
}
struct Long long_echo(int before, struct Long given, int after)
{
    seen = before * 100 + after;
    return given;
}
struct Wide wide_echo(int before, struct Wide given, int after)
{
    seen = before * 100 + after;
    return given;
}
struct Bits bits_echo(int before, struct Bits given, int after)
{
    seen = before * 100 + after;
    return given;
}
struct Float float_echo(int before, struct Float given, int after)
{
    seen = before * 100 + after;
    return given;
}
struct Double double_echo(int before, struct Double given, int after)
{
    seen = before * 100 + after;
    return given;
}
struct Inner inner_echo(int before, struct Inner given, int after)
{
    seen = before * 100 + after;
    return given;
}
struct Huge huge_echo(int before, struct Huge given, int after)
{
    seen = before * 100 + after;
    return given;
}
struct Pair pair_echo(int before, struct Pair given, int after)
{
    seen = before * 100 + after;
    return given;
}
struct Function function_echo(int before, struct Function given, int after)
{
    seen = before * 100 + after;
    return given;
}
