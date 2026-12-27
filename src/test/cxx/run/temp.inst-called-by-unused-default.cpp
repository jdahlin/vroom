/* cxx-run-flags: -std=c++20 -w */
/* vtest-expect exit=0
   [temp.inst]/4, [class.mem]/10, [dcl.fct.default]/9: what a default member
   initializer or a default argument calls is instantiated where a constructor,
   an aggregate initialization or a call uses the default, and not where it is
   written: a class whose constructors another unit defines may name a type
   that is never complete here.  Each use has the definition it needs */
struct Never;

template <class T> T *make()
{
    static_assert(sizeof(T) > 0);
    return new T();
}
template <class T> struct Member {
    T *held;
    Member(T *p) : held(p) {}
    T *get() const { return held; }
};

/* (as Blink's FetchRequestData) */
class Elsewhere {
  public:
    Elsewhere();
    Elsewhere(int);
    Never *get() const { return member.get(); }

  private:
    Member<Never> member = make<Never>();
    Member<Never> listed{make<Never>()};
};
struct UnusedAggregate {
    Member<Never> member = make<Never>();
};
struct UnusedImplicit {
    UnusedImplicit(const UnusedImplicit &) = default;
    UnusedImplicit(Member<Never> m) : member(m) {}
    Member<Never> member = make<Never>();
};
void unused_argument(Member<Never> m = make<Never>());
struct UnusedMethod {
    void method(Member<Never> m = make<Never>());
};

/* the uses */
template <int N> int number() { return N; }
template <int N> struct Number {
    int value;
    Number() : value(number<N>()) {}
    explicit Number(int more) : value(number<N>() + more) {}
    int get() const { return value; }
};

struct Implicit {
    int a = number<1>();
    Number<2> b;
};
struct Around {
    Implicit inner;
    int c = number<3>();
};
struct Written {
    Written() {}
    explicit Written(int) : a(0) {}
    int a = number<4>();
    int b = Number<5>(1).get();
};
struct Defaulted {
    Defaulted() = default;
    int a = number<6>();
};
struct Outside {
    Outside();
    int a = number<7>();
};
Outside::Outside() {}
struct Aggregate {
    int first;
    int a = number<8>();
};
struct Union {
    union {
        int a = number<9>();
        float f;
    };
};
template <class T> struct Generic {
    int a = number<sizeof(T) + 100>();
    T b = number<10>();
};
struct Derived : Implicit {
    using Implicit::Implicit;
    int d = number<11>();
};
struct Closure {
    int a = [](int x) { return x + number<12>(); }(number<13>());
};

int argument(int a = number<14>()) { return a; }
int twice(int a = argument() + number<15>()) { return a; }
struct Method {
    int method(int a = number<16>()) { return a; }
    int nested = twice() + method();
};
template <class T> int generic_argument(T t, int a = number<17>())
{
    return t + a;
}
struct Constructed {
    int value;
    Constructed(int a = number<18>()) : value(a) {}
};
struct Holds {
    Constructed one;
    Constructed two[2];
};
/* the class first default constructed in a default nothing uses */
struct Shared {
    int a = number<19>();
};
struct First {
    First();
    Shared shared = Shared();
};
int local()
{
    struct Local {
        int a = number<20>();
    } object;
    int inner(int = number<21>());
    return object.a + inner();
}
int inner(int a) { return a; }

int main()
{
    Around around;
    if (around.inner.a != 1 || around.inner.b.get() != 2 || around.c != 3)
        return 1;
    Written written;
    if (written.a != 4 || written.b != 6 || Written(1).a != 0)
        return 2;
    if (Defaulted().a != 6 || Outside().a != 7)
        return 3;
    Aggregate aggregate{1};
    Aggregate designated{.first = 2};
    Aggregate parenthesized(3);
    if (aggregate.a != 8 || designated.a != 8 || parenthesized.a != 8)
        return 4;
    if (Union().a != 9)
        return 5;
    Generic<char> generic;
    if (generic.a != 101 || generic.b != 10)
        return 6;
    if (Derived().d != 11 || Closure().a != 25)
        return 7;
    if (twice() != 29 || Method().nested != 45)
        return 8;
    if (generic_argument(1) != 18)
        return 9;
    Holds holds;
    if (holds.one.value != 18 || holds.two[1].value != 18)
        return 10;
    Shared *shared = new Shared();
    if (shared->a != 19)
        return 11;
    delete shared;
    if (local() != 41)
        return 12;
    return 0;
}
