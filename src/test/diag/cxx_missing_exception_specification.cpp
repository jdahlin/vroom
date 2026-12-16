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

/* with C linkage too, unless a system header declares the first */
extern "C" void c_function(int) noexcept;
extern "C" void c_function(int);
extern "C" void c_hidden(int) noexcept;
void in_block()
{
    void c_hidden(int);
}

/* not where the attribute says it */
int attributed(int) noexcept;
int attributed(int) __attribute__((nothrow));
__attribute__((nothrow)) int attributed(int);

/* nor of a builtin, which the compiler declares */
extern "C" int __builtin_abs(int);
extern "C" int __builtin_abs(int);
