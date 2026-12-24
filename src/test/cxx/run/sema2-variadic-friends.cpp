/* cxx-run-flags: -fsema2 */
/* [ext:clang_later_edition_features] C++26's friend A, Ts...;; trailing return
   types of any declarator; anonymous unions; conversions deduction checks */
extern "C" int printf(const char *, ...);

struct A;
struct B;
struct C;

template <typename... Pack> class X
{
    friend Pack...;
    static int f()
    {
        return sizeof...(Pack);
    }
};

class Y
{
    friend A, int, B, struct C;
    static int g()
    {
        return 40;
    }
};

template <typename T, typename... Ts> class Z
{
    friend T, X<Ts>..., C;
    static int h()
    {
        return 7;
    }
};

struct A {
    int value = X<A>::f() + Y::g() + Z<A, B>::h();
};
struct B {
    int value = X<C, B>::f() + Y::g();
};
struct C {
    int value = X<A, B, C>::f() + Y::g() + Z<A>::h();
};

static int three()
{
    return 3;
}
static auto (*pointer)() -> int = three;
static auto (&reference)() -> int = three;

static int apply(auto (*f)()->int)
{
    return f() + 1;
}

/* [temp.deduct]/7: the parameters are substituted first */
template <class T> auto chosen(typename T::type) -> typename T::other
{
    return {};
}
template <class T> int chosen(...)
{
    return 5;
}

/* CWG1391: the conversion fails before the return type is made */
template <typename T> struct Error {
    typedef typename T::error type;
};
template <typename T> typename Error<T>::type converted(void *, T);
template <typename T> int converted(int, T)
{
    return 6;
}

struct Empty {
};

template <typename W> struct Base {
    int n = 9;
};
template <typename W> struct Derived : Base<W> {
    int read()
    {
        return this->Derived::Base::n;
    }
};

int main()
{
    printf("%d %d %d\n", A().value, B().value, C().value);
    printf("%d %d %d\n", pointer(), reference(), apply(three));
    printf("%d %d %d\n", chosen<int>(0), converted(1, Empty()),
           Derived<int>().read());
}
