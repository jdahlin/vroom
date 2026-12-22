/* sema2: [ext:gnu_attributes] trivial_abi: an object with a destructor is
 * passed and returned in registers, and the function called destroys it.
 *
 * Why: a caller and a callee compiled by clang expect it there.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * FLAGS: -std=c++20 -fsema2
 * TEXT: _Z4read5Owner: \tmovl\t\(%rdi\)
 * TEXT: _Z4read5Owner: \tcallq\tdrop
 * TEXT: _Z4callPi: \tjmp\t_Z4read5Owner
 * NO-TEXT: _Z4callPi: drop
 * TEXT: _Z4givePi: \tmovq\t%rdi, %rax
 */
extern "C" void drop(int *) noexcept;
struct [[clang::trivial_abi]] Owner {
    int *p;
    explicit Owner(int *p) noexcept : p(p)
    {
    }
    Owner(Owner &&o) noexcept : p(o.p)
    {
        o.p = 0;
    }
    ~Owner()
    {
        drop(p);
    }
};
__attribute__((noinline)) int read(Owner o)
{
    return *o.p;
}
int call(int *p)
{
    return read(Owner(p));
}
Owner give(int *p)
{
    return Owner(p);
}
