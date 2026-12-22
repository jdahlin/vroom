/* cxx-run-flags: -std=c++20 -fsema2 */
/* cxx-run-requires: os!=windows */
/* (not on Windows: sema2 lowers no pointer to member of the Microsoft ABI) */
/* [temp.dep.expr], [temp.names]: the addresses of members named through a
   dependent qualifier */
struct Op {
    int field;
    int get() const { return field; }
    int operator+(int a) const { return field + a; }
};

template <class T> int values()
{
    int T::*m = &T::field;
    int (T::*mf)() const = &T::get;
    T t{3};
    return t.*m + (t.*mf)();
}
/* E4: operator-function-id through a qualifier */
template <class T> int by_operator()
{
    T t{10};
    int (T::*p)(int) const = &T::operator+;
    return (t.*p)(1) + t.operator+(2) + t.T::operator+(3);
}

/* E4: conversion functions by address */
struct Addressed {
    operator int() { return 8; }
    operator long() { return 9; }
};
template <class T> int converted(T t)
{
    int (T::*to_int)() = &T::operator int;
    long (T::*to_long)() = &T::operator long;
    return (t.*to_int)() + static_cast<int>((t.*to_long)());
}
int main()
{
    if (values<Op>() != 3 + 3)
        return 1;
    if (by_operator<Op>() != 11 + 12 + 13)
        return 2;
    Addressed addressed;
    int (Addressed::*plain)() = &Addressed::operator int;
    if (converted(addressed) != 17 || (addressed.*plain)() != 8)
        return 3;
    return 0;
}
