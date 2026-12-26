/* diag-vxx-flags: --target=x86_64-pc-windows-msvc -std=c++20 -pedantic */
/* [impl.msvc] a static declaration after one that is not: an extension on Windows, an error elsewhere */
void f(int);
static void f(int)
{
}
void g()
{
    f(1);
}
