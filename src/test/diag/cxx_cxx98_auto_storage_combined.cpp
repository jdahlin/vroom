/* [dcl.stc]/1 of C++03: auto is a storage class beside a type, at most one */
/* diag-flags: -std=c++98 */
/* diag-differs: clang words it as auto the placeholder */
void f()
{
    auto int ok = 0;
    auto static int x;
}
