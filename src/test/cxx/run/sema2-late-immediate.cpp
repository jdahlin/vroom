/* cxx-run-flags: -fsema2 -std=c++20 */
/* annotate's arguments, several assume attributes, __builtin_classify_type,
   __builtin_verbose_trap's strings, default arguments whose immediate
   invocation has its value only where they are used, and functions a
   template's definition makes immediate */
extern "C" int printf(const char *, ...);

constexpr int three = 3;
[[clang::annotate("first", three, 4 + 1)]] int annotated = 7;
template <int N> struct Annotated
{
    [[clang::annotate("member", N)]] int value = N;
};

int assumed(int x)
{
    [[assume(x > 0), assume(x < 100)]];
    return x / 2;
}

/* [dcl.fct.default]/9: defined after the default argument */
consteval int later();
int with_default(int x = later())
{
    return x;
}
consteval int later()
{
    return 42;
}

/* [temp.param]/9: a default template argument, a constant expression */
consteval int size();
template <int N = size()> int sized()
{
    return N;
}
consteval int size()
{
    return 5;
}

consteval int twice(int x)
{
    return x * 2;
}
struct Holder
{
    int value = twice(4);
};
constexpr Holder held(auto)
{
    return Holder{};
}
constexpr int doubled(auto x)
{
    return twice(x);
}

const char *const category = "category";
void checked(bool fails)
{
    if (fails)
        __builtin_verbose_trap(category, "a reason");
}

struct Point
{
    int x;
};

int main()
{
    printf("%d %d\n", annotated, Annotated<9>{}.value);
    printf("%d\n", assumed(10));
    printf("%d %d\n", with_default(), with_default(1));
    printf("%d %d\n", sized(), sized<6>());
    printf("%d %d\n", held(1).value, doubled(21));
    checked(false);
    printf("%d %d %d\n", __builtin_classify_type(1),
           __builtin_classify_type(&annotated),
           __builtin_classify_type(&Point::x));
    return 0;
}
