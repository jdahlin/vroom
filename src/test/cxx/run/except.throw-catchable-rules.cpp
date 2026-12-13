/* cxx-run-flags: -fexceptions */
// A thrown object is caught as the rules of [except.handle] say: an over-aligned object stays
// aligned, a pointer takes a handler that adds const, a private base takes none, and an ambiguous base
// takes none.
#include <stdint.h>

struct alignas(16) Wide {
    int v;
};

struct P {};
struct Hidden : private P {};

struct L : P {};
struct R : P {};
struct Both : L, R {};

int over_aligned()
{
    try {
        throw Wide{1};
    } catch (const Wide &w) {
        return (reinterpret_cast<uintptr_t>(&w) & 15) != 0;
    }
    return 0;
}

int qualified_pointer()
{
    int x = 0;
    try {
        throw &x;
    } catch (const int *p) {
        return p != &x;
    }
    return 0;
}

int private_base()
{
    try {
        throw Hidden();
    } catch (const P &) {
        return 1;
    } catch (...) {
    }
    return 0;
}

int ambiguous_base()
{
    try {
        throw Both();
    } catch (const P &) {
        return 1;
    } catch (...) {
    }
    return 0;
}

int main()
{
    if (over_aligned())
        return 1;
    if (qualified_pointer())
        return 2;
    if (private_base())
        return 3;
    if (ambiguous_base())
        return 4;
    return 0;
}
