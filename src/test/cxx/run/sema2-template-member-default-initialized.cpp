/* cxx-run-flags: -std=c++20 */
/* a class template's static data member that its template writes without an
   initializer is default-initialized in each specialization, a constexpr one
   too ([dcl.init]/12, [dcl.constexpr]/10) */
extern "C" int printf(const char *, ...);

struct Empty {};
struct Three {
    int i = 3;
};
struct Made {
    int i;
    constexpr Made() : i(4) {}
};

template <class T> struct InClass {
    static constexpr T x;
};
template <class T> struct Redeclared {
    static const T x;
};
template <class T> constexpr T Redeclared<T>::x;
template <class T> struct Plain {
    static inline T x;
    static inline T list[2];
};

const Empty *empty = &InClass<Empty>::x;
const Three *in_class = &InClass<Three>::x;
const Made *made = &InClass<Made>::x;
const Three *redeclared = &Redeclared<Three>::x;
static_assert(InClass<Three>::x.i == 3);
using Two = Three[2];
static_assert(InClass<Two>::x[1].i == 3);

int main()
{
    printf("%d %d %d %d\n", empty != nullptr, in_class->i, made->i,
           redeclared->i);
    printf("%d %d %d\n", InClass<Two>::x[1].i, Plain<int>::x,
           Plain<Three>::list[1].i);
}
