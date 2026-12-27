/* vtest-expect exit=0
   [impl.clang]: memcpy in a constant expression, of objects of a class the
   call does not name: whether it is trivially copyable is found out then */
struct Pair {
    int a, b;
};
struct Whole {
    Pair pairs[2];
};
constexpr void copy(void *to, const void *from, unsigned long n)
{
    __builtin_memcpy(to, from, n);
}
constexpr int copied()
{
    Pair from[2] = {{1, 2}, {3, 4}}, to[2] = {};
    copy(to, from, sizeof from);
    Whole one = {{{5, 6}, {7, 8}}}, other = {};
    copy(&other, &one, sizeof one);
    return to[1].a * 10 + to[0].b + other.pairs[1].b * 100;
}
static_assert(copied() == 832);

struct Owner {
    int a;
    constexpr Owner(int x) : a(x) {}
    constexpr Owner(const Owner &o) : a(o.a + 1) {}
};
constexpr bool copies_owner()
{
    Owner from(1), to(2);
    copy(&to, &from, sizeof from);
    return true;
}
/* (Owner is not trivially copyable) */
static_assert(!__builtin_constant_p(copies_owner()));

int main() { return copied() != 832; }
