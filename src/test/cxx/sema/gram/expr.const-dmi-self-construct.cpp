// [expr.const]/5.3: invoking an implicit default constructor of a class
// while its default member initializer is being analysed is not a constant
// expression.
struct A { /*% error */
    int k = []() {
        static_assert(A().k == 0); // expected-error {{not an integral constant expression}}
        return 0;
    }();
};
