/* [impl.clang], Microsoft's ABI: a member function returns every class in the
 * caller's object, whose address comes after `this` and is returned in rax;
 * another function returns a small aggregate in rax.
 *
 * TARGET: x86_64-pc-windows-msvc
 * LEVEL: -O2
 * FLAGS: -std=c++20 -fno-exceptions
 * MATCH: "?member@S@@QEAA?AUSmall@@H@Z": ^(?:.*\n)*?\t(movl|addl)\t\(%rcx\), [^\n]*\n
 * MATCH: "?member@S@@QEAA?AUSmall@@H@Z": ^(?:.*\n)*?\tmovl\t%\w+, \(%rdx\)\n
 * MATCH: "?member@S@@QEAA?AUSmall@@H@Z": \tmovq\t%rdx, %rax\n
 * MATCH: "?plain@@YA?AUSmall@@H@Z": \t(movl\t%ecx, %eax|leal\t[^\n]*, %eax)\n
 * MATCH: "?call@@YAHAEAUS@@@Z": \tleaq\t[^\n]*, %rdx\n(?:.*\n)*?\tcallq\t"\?member@S@@QEAA\?AUSmall@@H@Z"
 */
struct Small {
    int value;
};
struct S {
    int base;
    Small member(int x);
};

[[gnu::noinline]] Small S::member(int x)
{
    return {base + x};
}

Small plain(int x)
{
    return {x};
}

int call(S &s)
{
    return s.member(1).value;
}
