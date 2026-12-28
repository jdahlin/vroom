//% skip when=arch:wasm32 why=assumes LP64 (a 64-bit long or pointer): with clang it passes for wasm64 and fails its own checks for wasm32
/* cxx-run-flags: -std=c++20 */
/* cxx-run-requires: os!=windows */
// [intro.object]/9: two empty subobjects of one type are at different addresses, also where one is in a virtual base that
// shares its place with a base before ([abi:class-types] II); the primary base is one that no base has as its own (I)
struct E {};
struct P : E {
    virtual int f() { return 1; }
};
struct Q : virtual P {};
struct R : Q {
    [[no_unique_address]] E m;
};
struct R2 : Q, E {};
static_assert(sizeof(R) == 16);
static_assert(sizeof(R2) == 16);

struct C1 {};
struct C5 {
    virtual int f5() { return 5; }
};
struct C7 {
    virtual int f7() { return 7; }
};
struct C9 : virtual C1 {};
struct C12 : virtual C9 {};
struct C15 : C5, C12, virtual C7 {};
struct C18 : virtual C15 {};
static_assert(sizeof(C15) == 24);
static_assert(sizeof(C18) == 24);

template <class T> long at(void *whole, T *part) { return reinterpret_cast<char *>(part) - static_cast<char *>(whole); }

int main()
{
    R r;
    P *p = &r;
    E *e = p;
    if (at(&r, &r.m) != 8 || at(&r, e) != 0 || p->f() != 1)
        return 1;
    C18 c;
    C7 *c7 = &c;
    C5 *c5 = &c;
    if (at(&c, c7) != 0 || at(&c, c5) != 8)
        return 2;
    return c7->f7() + c5->f5() - 12;
}
