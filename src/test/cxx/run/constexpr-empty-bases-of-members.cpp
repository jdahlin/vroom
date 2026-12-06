// [intro.object]/9 in constant evaluation: an empty base class of a class
// with members, constructed in a constant initialization (two of them in
// one object), and a static_cast from it back to the derived class.
struct Bottom {
    constexpr Bottom() {}
};
struct Base : Bottom {
    constexpr Base(int a = 42) : a(a) {}
    int a;
};
struct Base2 : Bottom {
    constexpr Base2(const int &r) : r(r) {}
    int q = 123;
    const int &r;
};
struct Derived : Base, Base2 {
    constexpr Derived() : Base(76), Base2(a) {}
    int c = r + 1;
};
constexpr Derived derived;
static_assert(derived.a == 76, "");
static_assert(derived.q == 123, "");
static_assert(derived.c == 77, "");
static_assert(&derived.r == &derived.a, "");

struct Empty {};
struct Full : Empty {
    int n;
};
constexpr int member_of(const Empty &e) { return static_cast<const Full &>(e).n; }
static_assert(member_of(Full{{}, 5}) == 5, "");

int c_of(const Derived &x) { return x.c; }
int r_of(const Derived &x) { return x.r; }

int main()
{
    Derived d;
    if (d.c != 77 || c_of(derived) != 77 || r_of(derived) != 76 ||
        member_of(Full{{}, 9}) != 9)
        return 1;
    return 0;
}
