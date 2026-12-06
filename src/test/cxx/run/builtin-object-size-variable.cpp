/* [ext:clang_builtin_functions] __builtin_object_size in a constant
   expression, as clang's: the bytes to the end of the variable (types 0
   and 2) or of the array the pointer is into (1 and 3), 0 past it; the
   operand's effects are not evaluated */
typedef __SIZE_TYPE__ size_t;

char g[16];
int h[4];
struct S {
    int a;
    char b[6];
} s;

static_assert(__builtin_object_size(&g[3], 0) == 13, "");
static_assert(__builtin_object_size(&g[3], 1) == 13, "");
static_assert(__builtin_object_size(&g[3], 3) == 13, "");
static_assert(__builtin_object_size(&g[16], 0) == 0, "");
static_assert(__builtin_object_size(&h[1], 0) == 12, "");
static_assert(__builtin_object_size(&s, 0) == sizeof(S), "");
static_assert(__builtin_object_size(&s + 1, 0) == 0, "");
static_assert(__builtin_dynamic_object_size(&g[3], 2) == 13, "");

constexpr size_t local()
{
    int k = 5;
    char cs[10] = {};
    return __builtin_object_size(&cs[k], 0);
}
static_assert(local() == 5, "");

constexpr int unchanged()
{
    int i = 0;
    int a = 0;
    return static_cast<int>(__builtin_object_size((i = 1, &a), 0)) + 10 * i;
}
static_assert(unchanged() == static_cast<int>(sizeof(int)), "");

int main()
{
    constexpr size_t n = local();
    constexpr int same = unchanged();
    if (n != 5)
        return 1;
    return same != static_cast<int>(sizeof(int));
}
