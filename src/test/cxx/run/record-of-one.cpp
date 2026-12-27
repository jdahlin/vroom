/* cxx-run-units: record-of-one-c.c */
/*
 * record-of-one.cpp: a record whose only member is a scalar, passed to C and returned.  Why: WebAssembly has such a
 * record as the scalar, and C++ made an i64 of an int's and an address of a pointer's (Skia's use of wuffs).
 */
#include "units/record-of-one.h"

int main()
{
    int failed = 0;
    {
        Int given = {7};
        Int back = int_echo(1, given, 2);
        if (!(back.v == given.v) || seen != 102)
            failed |= 1 << 0;
        seen = 0;
    }
    {
        Char given = {7};
        Char back = char_echo(1, given, 2);
        if (!(back.v == given.v) || seen != 102)
            failed |= 1 << 1;
        seen = 0;
    }
    {
        Short given = {-7};
        Short back = short_echo(1, given, 2);
        if (!(back.v == given.v) || seen != 102)
            failed |= 1 << 2;
        seen = 0;
    }
    {
        Flag given = {true};
        Flag back = flag_echo(1, given, 2);
        if (!(back.v == given.v) || seen != 102)
            failed |= 1 << 3;
        seen = 0;
    }
    {
        Pointer given = {"text"};
        Pointer back = pointer_echo(1, given, 2);
        if (!(back.v == given.v) || seen != 102)
            failed |= 1 << 4;
        seen = 0;
    }
    {
        IntArray given = {{-9}};
        IntArray back = intarray_echo(1, given, 2);
        if (!(back.v[0] == given.v[0]) || seen != 102)
            failed |= 1 << 5;
        seen = 0;
    }
    {
        Long given = {11};
        Long back = long_echo(1, given, 2);
        if (!(back.v == given.v) || seen != 102)
            failed |= 1 << 6;
        seen = 0;
    }
    {
        Wide given = {1LL << 40};
        Wide back = wide_echo(1, given, 2);
        if (!(back.v == given.v) || seen != 102)
            failed |= 1 << 7;
        seen = 0;
    }
    {
        Bits given = {-3};
        Bits back = bits_echo(1, given, 2);
        if (!(back.v == given.v) || seen != 102)
            failed |= 1 << 8;
        seen = 0;
    }
    {
        Float given = {{2}};
        Float back = float_echo(1, given, 2);
        if (!(back.v[0] == given.v[0]) || seen != 102)
            failed |= 1 << 9;
        seen = 0;
    }
    {
        Double given = {3};
        Double back = double_echo(1, given, 2);
        if (!(back.v == given.v) || seen != 102)
            failed |= 1 << 10;
        seen = 0;
    }
    {
        Inner given = {{13}};
        Inner back = inner_echo(1, given, 2);
        if (!(back.v.v == given.v.v) || seen != 102)
            failed |= 1 << 11;
        seen = 0;
    }
    {
        Huge given = {17};
        Huge back = huge_echo(1, given, 2);
        if (!(back.v == given.v) || seen != 102)
            failed |= 1 << 12;
        seen = 0;
    }
    {
        Pair given = {19, 20};
        Pair back = pair_echo(1, given, 2);
        if (!(back.v == given.v) || seen != 102)
            failed |= 1 << 13;
        seen = 0;
    }
    {
        Function given = {twice};
        Function back = function_echo(1, given, 2);
        if (!(back.v == given.v) || seen != 102)
            failed |= 1 << 14;
        seen = 0;
    }
    if (function_echo(1, {twice}, 2).v(4) != 8)
        failed |= 1 << 20;
    return failed != 0;
}
