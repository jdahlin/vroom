/* [expr.const]: a reference usable in constant expressions names its
   object, whose value is read when the program runs */
extern "C" int printf(const char *, ...);

struct S {
    int id, other;
};

extern S g;
static constexpr int &part = g.other;
const int &const_part = g.other;
extern int n;
constexpr int &whole = n;
int a = part, b = const_part, c = whole;
S g = {7, 8};
int n = 9;

S pair = {1, 2};
static constexpr int &second = pair.other;
int copied = second;

struct K {
    static constexpr int &member = pair.other;
};

constexpr int fixed = 4;
constexpr const int &to_fixed = fixed;
constexpr const int &to_temporary = 5;

int main()
{
    static constexpr int &local = pair.id;
    printf("%d %d %d %d\n", a, b, c, copied);
    printf("%d %d %d\n", part, const_part, whole);
    printf("%d %d %d\n", second, K::member, local);
    pair.other = 20;
    g.other = 30;
    n = 40;
    printf("%d %d %d %d\n", second, K::member, part, whole);
    printf("%d %d %d\n", second + 1, to_fixed, to_temporary);
    return 0;
}
