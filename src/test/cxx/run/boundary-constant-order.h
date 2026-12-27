#pragma once
struct Triple {
    int a, b, c;
};
template <class T> Triple scaled(T by)
{
    constexpr Triple base = {1, 2, 3};
    Triple made = base;
    made.a *= by;
    return made;
}
inline Triple twice() { return scaled(2); }
