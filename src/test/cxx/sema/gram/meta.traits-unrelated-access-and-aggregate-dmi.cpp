// RUN: %clang_cc1 -std=c++20 -fsyntax-only -verify %s
// expected-no-diagnostics
// [dcl.init]/17.6.2.2, [meta.unary.prop], [meta.rel]/5: parenthesized
// aggregate constructibility uses ordinary aggregate initialization (including
// default member initializers), and constructibility/convertibility check
// access in an unrelated context.

int global_i;
struct AggregateWithRefDMI {
    int n;
    int &r = global_i;
};
AggregateWithRefDMI aggr(1);
static_assert(__is_constructible(AggregateWithRefDMI, int));

struct Base {};
struct Derived : private Base {
    static void check() {
        static_assert(!__is_convertible(Derived *, Base *));
        static_assert(!__is_convertible(Derived &, Base &));
        static_assert(!__is_convertible(Derived, Base));
    }
};

struct PrivateCtor {
  private:
    PrivateCtor(int);

  public:
    static void check() {
        static_assert(!__is_constructible(PrivateCtor, int));
    }
};
