// turns(4000000) takes the compiler a second or two
#pragma once
constexpr unsigned long turns(unsigned long n)
{
    unsigned long x = n;
    for (unsigned long i = 0; i < n; i++)
        x = x * 5 + i;
    return x;
}
