// [class.access.nest]/1 and [class.access.base]/5: a nested class of the
// derived class, and a friend of a class derived from the protected base's
// class, may convert through a virtual base; an unrelated class may not.
struct V {};
struct A : private virtual V {
    struct N {
        static V *f(A *p) { return p; }
    };
};
struct A2 : protected virtual V {};
struct F;
struct B : A2 {
    friend struct F;
};
struct F {
    static V *f(B *p) { return p; }
};
struct A3 : private virtual V {};
struct G {
    static V *f(A3 *p) { return p; } // expected-error {{inaccessible}}
};
