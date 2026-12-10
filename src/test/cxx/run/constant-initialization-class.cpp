// [basic.start.static]/2: a variable of class or array type that a constexpr
// call initializes is constant-initialized without being constexpr, so an
// earlier dynamic initializer already reads its value
struct S {
    int n;
    const char *name;
};
struct Pair {
    S first, second;
};
constexpr S make(int n)
{
    return {n, "x"};
}

volatile int zero;
extern const S single;
extern Pair pair;
extern S many[2];
int early = zero + single.n + pair.second.n + many[1].n;

const S single = make(1);
Pair pair = {make(2), make(30)};
S many[2] = {make(4), make(500)};

int local()
{
    static S s = make(7);
    return s.n++;
}

int main()
{
    if (early != 531)
        return 1;
    return local() != 7 || local() != 8;
}
