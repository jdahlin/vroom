/* cxx-run-vflags: -fvir-cxx=only */
/* The direct builder asks the C lowering whether a comparison with a
   constexpr member folds; an operand the C lowering cannot build outside its
   function (an assignment's address) is not the unit's error. */
extern "C" int printf(const char *, ...);

struct S {
    int v;
};
extern constexpr S s{1};

__attribute__((noinline)) int assigned(int x)
{
    if (s.v == *&(x = 2))
        return x;
    return x + 10;
}

__attribute__((noinline)) int added(int x)
{
    if (s.v == *&(x += 1))
        return x;
    return -x;
}

int main(int argc, char **)
{
    printf("%d %d %d\n", assigned(argc), added(argc - 1), added(argc));
}
