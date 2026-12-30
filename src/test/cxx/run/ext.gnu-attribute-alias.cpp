//% skip when=os:windows why=it names its targets by their Itanium symbols
/* cxx-run-requires: os!=darwin */
/* [ext:gnu_attributes] alias("symbol"): a second name of a function or variable
   defined here, also of one that nothing else uses or that is emitted only
   where it is used, and of another alias (Qt's qversiontagging.cpp). */
extern "C" int function(int x)
{
    return x + 1;
}
int other(int) __attribute__((alias("function")));
extern "C" int weak_one(int) __attribute__((weak, alias("function")));

extern "C" {
inline int inline_function()
{
    return 5;
}
}
int of_inline() __attribute__((alias("inline_function")));

static int internal()
{
    return 6;
}
int of_internal() __attribute__((alias("_ZL8internalv")));

template <class T> T instantiated(T x)
{
    return x * 2;
}
template int instantiated(int);
int of_instantiated(int) __attribute__((alias("_Z12instantiatedIiET_S0_")));

extern const char tag = 7;
#define TAG "g"
extern __attribute__((alias("ta" TAG))) const char tag_6_0;

int v = 1;
extern int w __attribute__((alias("v")));
extern int x __attribute__((alias("w")));
inline int inline_variable = 9;
extern int of_inline_variable __attribute__((alias("inline_variable")));
int named __asm__("assembler_name") = 11;
extern int of_named __attribute__((alias("assembler_name")));

/* made an alias after its use */
extern int late;
int read_late()
{
    return late;
}
int target_of_late = 12;
extern int late __attribute__((alias("target_of_late")));

struct S {
    static int member __attribute__((alias("v")));
};

namespace N
{
extern "C" int c_variable;
int c_variable = 13;
__attribute__((visibility("hidden"))) extern int d
    __attribute__((alias("c_variable")));
} // namespace N

int main()
{
    if (other(1) != 2 || weak_one(2) != 3)
        return 1;
    if (of_inline() != 5 || of_internal() != 6 || of_instantiated(4) != 8)
        return 2;
    if (tag_6_0 != 7 || of_inline_variable != 9 || of_named != 11)
        return 3;
    if (read_late() != 12 || N::d != 13)
        return 4;
    v = 1;
    w = 7;
    int a = v;
    v = 2;
    int b = w;
    x = 3;
    int c = v;
    S::member = 4;
    if (a != 7 || b != 2 || c != 3 || v != 4)
        return 5;
    /* (one object, whatever its names: not folded to false) */
    bool same = &w == &v, chained = &v == &x, function_too = other == function;
    if (!same || !chained || !function_too)
        return 7;
    int *volatile p = &v;
    int *volatile q = &w;
    return p == q ? 0 : 6;
}
