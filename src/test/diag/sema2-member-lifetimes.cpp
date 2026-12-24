/* diag-vxx-flags: -std=c++20 -fsema2 -fsyntax-only */
// [class.base.init]/8, /11: a reference member bound to a temporary by a
// mem-initializer or a default member initializer; [basic.link]/8,
// [basic.def.odr]/10: used, not defined, of a type without linkage;
// [class.protected]/1: a protected base class on the way to the member.
struct Object {
    Object();
    ~Object();
    int n;
};
struct Written {
    const Object &r;
    Object &&x;
    const int &i;
    Written() : r(Object()), x{}, i(42) {}
    Written(Object &o) : r(o), x(static_cast<Object &&>(o)), i(o.n) {}
};
struct Subobject {
    const int &n;
    Subobject() : n(Object().n) {}
};
struct Default {
    const int &d = 1;
    Default() {}
    Default(int &i) : d(i) {}
};
struct Implicit {
    const int &d = 1;
};
Implicit aggregate = {};
Implicit implicit;
struct Defaulted {
    Defaulted(int);
    Defaulted() = default;
    const int &d = 1;
};
Defaulted defaulted;
template <class T> struct Dependent {
    const T &t;
    Dependent() : t(T()) {}
};
Dependent<int> dependent;

template <class T> void of_type(T);
template <class T> void of_argument();
extern struct {
    int x;
} unnamed;
void uses()
{
    struct Local {
    };
    of_type(Local());
    of_type(1);
    of_argument<Local>();
    unnamed.x = 1;
}

struct Protected : protected Object {};
struct Through : Protected {
    int get(Protected &p) { return p.n; }
    int mine() { return n; }
};
struct Outer {
    int f();
    int g()
    {
        struct Inner {
            decltype(this->f()) x;
        };
        return 0;
    }
};
