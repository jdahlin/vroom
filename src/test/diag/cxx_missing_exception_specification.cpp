/* [except.spec]/4: a declaration without the noexcept-specifier of the one
   before it, in the namespace and in a block */
/* diag-vxx-flags: -std=c++20 */
int f(int) noexcept;
int f(int);
int h(int) noexcept;
void g()
{
    int h(int);
}
int k(int) noexcept;
void l()
{
    int k(int) noexcept;
    k(1);
}
