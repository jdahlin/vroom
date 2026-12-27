/* diag-vxx-flags: -std=c++20  */
/* [except.spec]: a block-scope declaration agrees with the function's */
void f() noexcept;
void g()
{
    void f();
}
