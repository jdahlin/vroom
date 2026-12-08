// Empty classes by value through the direct VIR builder: an argument is one
// byte in a general register on AAPCS64 Linux and nothing on SysV x86-64, a
// result is nothing (clang's ABI lowering).
/* cxx-run-vflags: -fvir-cxx=only */
struct Tag {};
struct Holder {
    Tag t;
};

[[gnu::noinline]] int pick(Tag, int a, Holder, int b)
{
    return a * 10 + b;
}

[[gnu::noinline]] Tag make(int)
{
    return Tag{};
}

[[gnu::noinline]] int use(int x)
{
    Tag t = make(x);
    Holder h{};
    return pick(t, x, h, x + 1);
}

int main()
{
    if (use(3) != 34)
        return 1;
    return 0;
}
