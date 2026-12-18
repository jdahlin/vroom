/* cxx-run-flags: -std=c++17 */
/* [dcl.fct]/5: an abstract pack declarator with an array suffix,
   int...[A], is a pack of array (adjusted to pointer) parameters. */
template <auto... A>
struct X {
    void f(int...[A]);
};

template <auto... A>
void X<A...>::f(int...[A])
{
}

int main()
{
    int a[1] = {0}, b[2] = {0, 0};
    X<1, 2>().f(a, b);
    return 0;
}
