/* cxx-run-flags: -std=gnu++98 */
/* [ext:gnu_complex] an imaginary constant keeps both its parts */
int main()
{
    _Complex double z = 2.0j;
    double *p = reinterpret_cast<double *>(&z);
    return !(p[0] == 0 && p[1] == 2);
}
