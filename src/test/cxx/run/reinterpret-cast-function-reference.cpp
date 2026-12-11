// A function lvalue cast to a reference to another function type, by
// reinterpret_cast or the cast notation, and back is the same function.
static int g(int x)
{
    return x + 1;
}

int main()
{
    void (&r)() = (void (&)())g;
    int (&b)(int) = reinterpret_cast<int (&)(int)>(r);
    void (&s)() = reinterpret_cast<void (&)()>(g);
    int (&c)(int) = (int (&)(int))s;
    if (&b != &g || &c != &g)
        return 1;
    return b(4) + c(1) - 7;
}
