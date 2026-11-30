// [dcl.spec.auto]/13: redeclarations of a function with a deduced return
// type use the same placeholder, before and after the definition; an
// explicit instantiation with the template's placeholder
auto f();
auto f() { return 42; }
auto f();

template <typename T> auto g(T t) { return t + 1; }
template auto g(int);

int main()
{
    if (f() != 42)
        return 1;
    if (g(1) != 2)
        return 2;
    if (g(2.5) != 3.5)
        return 3;
    return 0;
}
