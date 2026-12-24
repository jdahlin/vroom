/* cxx-run-flags: -fsema2 */
// [basic.lookup.argdep]/2, /4: a friend first declared in a class is called
// with a temporary of it, of a class derived from it and of its member class;
// [temp.dep.type]/5: X::n of a class the template's argument turns out to be;
// [temp.deduct]/8: a return type that is an array or function type;
// [class.mem]/5, [class.friend]: names that may be declared again.
struct A {
    int n = 1;
    template <class T> friend int of_template(T) { return 2; }
    friend int plain(const A &a) { return a.n; }
};
struct B : A {
    struct C {};
    friend int nested(C) { return 4; }
};
struct X {
    int n = 8;
};
template <class T> struct Y : T {
    int f() { return X::n; }
};
template <class T> T returned(T &);
long returned(...);
int array[3];

namespace N {
template <class T> struct Holder {
    struct Deep {
        int v = 16;
    };
};
template <class T> int adl(T &) { return 32; }
} // namespace N

// [dcl.link]/6: one function, declared in two linkage-specifications' places.
extern "C" int in_c(int);
int in_c(int);
extern "C++" int in_cxx(int);
int in_cxx(int);
extern "C" int in_c(int v) { return v; }
int in_cxx(int v) { return v + 1; }

struct Abstract : virtual X {
    virtual ~Abstract() = default;
    virtual int g() = 0;
};
struct Concrete : Abstract {
    int g() override { return X::n; }
};

int main()
{
    int sum = plain(A()) + plain(B()) + of_template(A()) + nested(B::C());
    if (sum != 8)
        return 1;
    if (Y<X>().f() != 8)
        return 2;
    static_assert(sizeof(returned(array)) == sizeof(long));
    static_assert(sizeof(returned(sum)) == sizeof(int));
    N::Holder<A>::Deep deep;
    if (adl(deep) != 32 || deep.v != 16)
        return 3;
    if (in_c(3) != 3 || in_cxx(3) != 4)
        return 4;
    int (*const(*from)[3])[2] = {};
    auto to = const_cast<int (*(*)[3])[2]>(from);
    if (to)
        return 5;
    return Concrete().g() == 8 ? 0 : 6;
}
