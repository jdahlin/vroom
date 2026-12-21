/* cxx-run-flags: -std=c++20 -fsema2 */
/* cxx-run-requires: cpu=x86_64, os!=windows */
// [ext:gnu_float128]: __float128, x86-64's.
int size_of(__float128 *)
{
    return sizeof(__float128);
}

int main()
{
    return sizeof(__float128) - 16;
}
