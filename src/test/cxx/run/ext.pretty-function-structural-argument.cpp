/* cxx-run-requires: os!=windows */
/* [ext:clang_predefined_names], [impl.clang]: __PRETTY_FUNCTION__ writes a
   template argument of class type with its values, a floating-point one, and the
   address of a subobject with the way to it.  Boost.PFR reads a field's name out
   of it (the .expect file is clang's output) */
extern "C" int printf(const char *, ...);

namespace n
{
struct S {
    int a;
    int b[3];
    struct {
        int x;
        double y;
    } q;
};
struct D : S {
    int z;
};
template <class T> struct W {
    T v;
    int w;
};
enum class E { k };
extern const S fake;
extern const D derived;
int array[4];
int table[2][3];
int x;
void function();
} // namespace n
union U {
    int i;
    float f;
};
struct Empty {
};
struct Derived : Empty {
    int q;
};
struct Members {
    char c;
    bool b;
    const char *p;
    unsigned u;
    double d;
    n::E e;
    int n::S::*member;
    int list[2];
    void (*f)();
    const int &r;
};

template <auto p> const char *f() { return __PRETTY_FUNCTION__; }
template <auto... p> const char *pack() { return __PRETTY_FUNCTION__; }
template <const int &r> const char *reference() { return __PRETTY_FUNCTION__; }
template <auto p> struct Holder {
    static const char *name() { return __PRETTY_FUNCTION__; }
};
#define PRINT(...) printf("%s\n", __VA_ARGS__)

int main()
{
    PRINT(f<n::W<const int *>{&n::fake.a, 2}>());
    PRINT(f<&n::fake>());
    PRINT(f<&n::fake.a>());
    PRINT(f<&n::fake.q.y>());
    PRINT(f<&n::fake.b>());
    PRINT(f<&n::fake.b[1]>());
    PRINT(f<n::fake.b>());
    PRINT(f<&n::derived.a>());
    PRINT(f<&n::derived.z>());
    PRINT(f<n::array>());
    PRINT(f<&n::array>());
    PRINT(f<&n::array[4]>());
    PRINT(f<&n::table[1][2]>());
    PRINT(f<n::table[1]>());
    PRINT(f<&n::x + 1>());
    PRINT(f<n::function>());
    PRINT(f<U{.f = 1.5f}>());
    PRINT(f<U{.i = 1}>());
    PRINT(f<n::W<n::W<int>>{{1, 2}, 3}>());
    PRINT(f<n::W<int *>{n::array, 0}>());
    PRINT(f<n::W<const n::S *>{&n::fake, 1}>());
    PRINT(f<Members{'a', true, nullptr, 6u, 1.25, n::E::k, &n::S::a, {1, 2},
                    n::function, n::x}>());
    PRINT(f<Empty{}>());
    PRINT(f<Derived{{}, 3}>());
    PRINT(f<1.5>());
    PRINT(f<-0.0f>());
    PRINT(f<&n::S::a>());
    PRINT(reference<n::array[1]>());
    PRINT(reference<n::x>());
    PRINT(pack<n::W<int>{1, 2}, &n::fake.b[1], 1u, 2.5>());
    PRINT(Holder<n::W<int>{1, 2}>::name());
    PRINT(Holder<&n::fake.b[1]>::name());
    return 0;
}
const n::S n::fake{};
const n::D n::derived{};
void n::function() {}
