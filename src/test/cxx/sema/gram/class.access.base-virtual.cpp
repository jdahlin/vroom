// [class.access.base]/4: accessibility of a virtual base class from a member
// function of a derived or unrelated class.
struct V {
    int x;
};
struct A : protected virtual V {};
struct B : A {
    V &ok() { return *this; }
};
struct P : private virtual V {};
struct Q : P {
    V &bad() { return *this; } // expected-error {{inaccessible}}
};

struct Enclosing : private virtual V {
    struct Nested {
        static V *f(Enclosing *p) { return p; }
    };
};

struct FriendTarget;
struct DerivedFriend : A {
    friend struct FriendTarget;
};
struct FriendTarget {
    static V *f(DerivedFriend *p) { return p; }
};
