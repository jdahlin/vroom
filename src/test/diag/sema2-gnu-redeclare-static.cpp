/* diag-vxx-flags: --target=x86_64-w64-mingw32 -std=c++20 */
/* [dcl.stc]/6 an extension of Microsoft's ABI alone (sema2-microsoft-redeclare-static.cpp) */
void f(int);
static void f(int)
{
}
