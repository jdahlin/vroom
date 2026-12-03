/* [basic.start.static]/3: a reference of static storage duration bound to
   another (non-constexpr) reference that is bound to a static object is
   initialized statically, as clang does (LLVM's CastingTest). */
struct bar {
    int a;
};

bar B;
extern bar &B1;
bar &B1 = B;
const bar &B3 = B1;

int main()
{
    if (&B3 != &B)
        return 1;
    B.a = 7;
    if (B3.a != 7)
        return 3;
    return 0;
}
