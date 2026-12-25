/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [dcl.constexpr]/5: the first subobject whose destructor is not constexpr:
   implicit and defaulted ones are as their own subobjects' are, and none
   where the class has a virtual base class */
struct Plain {
    ~Plain() {}
};
struct Defaulted {
    Plain p;
    ~Defaulted() = default;
};
struct Implicit {
    Plain p[2];
};
struct Empty {
};
struct Virtual : virtual Empty {
};
template <class T> struct Of {
    T t;
    ~Of() = default;
};
static_assert(!__is_literal_type(Defaulted) && !__is_literal_type(Implicit) &&
              !__is_literal_type(Of<Plain>));

struct Member {
    int i;
    Defaulted d;
    Implicit second;
    constexpr ~Member() {}
};
struct Array {
    Implicit a[2];
    constexpr ~Array() {}
};
struct Base : Of<Plain> {
    constexpr ~Base() {}
};
struct HoldsVirtual {
    Virtual v;
    constexpr ~HoldsVirtual() {}
};
struct Said {
    Plain p;
    constexpr ~Said() = default;
};
