/* diag-flags: -std=c++98 */
/* diag-differs: clang names the member and which special member is
   non-trivial; vcc reports the union or anonymous struct once */
// [class.union] before C++11: a member of a union, or [impl.clang] of an
// anonymous struct, shall have no non-trivial special member function.
struct NonTrivial {
    NonTrivial();
};
struct WithInitializer {
    int x = 0; // a C++11 extension before C++11: no longer trivial
};
union U {
    NonTrivial a;
};
struct S {
    struct {
        WithInitializer y;
    };
};
