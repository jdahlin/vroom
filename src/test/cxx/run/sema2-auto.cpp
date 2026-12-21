/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: [dcl.type.auto.deduct] a variable's auto deduced from its
   initializer as from a call: cv auto, cv auto *, cv auto & and auto &&,
   arrays and functions decayed, top-level cv-qualifiers dropped */
int g();
int h(int x) { return x + 1; }
const int k = 5;
int arr[3];
int main()
{
    auto a = k;
    static_assert(__is_same(decltype(a), int));
    const auto b = 2.0;
    auto *p = &a;
    const auto &r = a;
    auto &&lv = a;
    static_assert(__is_same(decltype(lv), int &));
    auto d = arr;
    auto f = h;
    const auto *cp = arr;
    auto x(3), y = 4;
    *p = 6;
    *arr = 1;
    /* 6 + 6 + 1 + 1 + 7 + 2 + 3 + 4 - 30 */
    return r + lv + *d + *cp + f(a) + int(b) + x + y - 30;
}
/* [dcl.type.decltype]/1: an entity's declared type, or the expression's
   with its value category */
struct S { long m; };
S s;
int i;
extern int &ref;
static_assert(__is_same(decltype(i), int));
static_assert(__is_same(decltype((i)), int &));
static_assert(__is_same(decltype(ref), int &));
static_assert(__is_same(decltype(s.m), long));
static_assert(__is_same(decltype((s.m)), long &));
static_assert(__is_same(decltype(i + 1), int));
static_assert(__is_same(decltype(k), const int));
decltype(i) declared = 7;
