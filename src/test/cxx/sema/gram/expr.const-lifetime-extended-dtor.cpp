// [expr.const]/13, [impl.clang]: a constexpr reference of static storage
// duration bound to a lifetime-extended temporary with a non-trivial
// destructor is not a constant expression.
struct A {
    bool b;
    constexpr ~A() {}
};
constexpr A &&a = A{false}; // expected-error {{must be initialized by a constant expression}}
constexpr const A &c = A{false}; // expected-error {{must be initialized by a constant expression}}
