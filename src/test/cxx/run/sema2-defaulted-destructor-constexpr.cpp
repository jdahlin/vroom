//% flags -fsema2
/* [dcl.constexpr]/5, [class.dtor]/9: a destructor defaulted on its first
   declaration is constexpr when its subobjects' are, whether or not it says
   so: its class is literal, and a member, an array's element or a base of a
   class with a constexpr destructor */
struct A {
    int *count;
    constexpr explicit A(int *count) : count(count) {}
    constexpr ~A() { ++*count; }
};
struct Defaulted {
    A a;
    ~Defaulted() = default;
};
template <class T> struct Of {
    T t;
    ~Of() = default;
};
static_assert(__is_literal_type(Defaulted) && __is_literal_type(Of<A>));

struct Member {
    Defaulted d;
    constexpr ~Member() { *d.a.count += 10; }
};
struct Array {
    Defaulted d[2];
    constexpr ~Array() { *d[0].a.count += 100; }
};
struct Base : Of<A> {
    constexpr ~Base() { *t.count += 1000; }
};

constexpr int destroyed()
{
    int count = 0;
    {
        Member m{{A(&count)}};
        Array a{{{A(&count)}, {A(&count)}}};
        Base b{{A(&count)}};
    }
    return count;
}
static_assert(destroyed() == 1114);

/* (each class of two of the one before: decided once for each, or 2^24
   visits) */
template <int N> struct Tower {
    Tower<N - 1> first, second;
};
template <> struct Tower<0> {
    Defaulted *none;
};
static_assert(__is_literal_type(Tower<24>));

int main()
{
    return destroyed() - 1114;
}
