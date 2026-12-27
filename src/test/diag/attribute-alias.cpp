/* diag-mode: -c */ /* diag-vxx-flags: -std=c++20 */
/* [ext:gnu_attributes] alias("symbol"): of a definition, and of what is not
   defined here */
int f()
{
    return 1;
}
int g() __attribute__((alias("f")));
int v = 3;
int w __attribute__((alias("v")));
int h() __attribute__((alias("_Z1fv")))
{
    return 2;
}
