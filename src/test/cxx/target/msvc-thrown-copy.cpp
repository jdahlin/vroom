// [impl.clang] x86_64-pc-windows-msvc: CatchableType names the copy constructor
// a const X is copied by, not the last one declared.
struct X {
    X();
    X(const X &);
    X(const volatile X &);
};
void f() { throw X(); }
