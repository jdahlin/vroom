//% skip when=os:windows why=ELF section names (its linker makes no __start_ and __stop_)
//% skip when=os:darwin why=ELF section names (Mach-O's are SEGMENT,SECTION)
/* vtest-expect exit=0
   [impl.clang]: an array of unknown bound may have no elements, as the
   linker's __start_ and __stop_ of a section: its address is compared at run
   time with another object's */
extern "C" {
int in_section __attribute__((section("named"))) = 1;
extern int __start_named[], __stop_named[];
}
int own;
int none[0];
int count()
{
    int n = 0;
    for (int *p = __start_named; p != __stop_named; p++)
        n += *p;
    return n;
}
int main()
{
    if (&in_section != __start_named)
        return 1;
    if (!(__start_named == &in_section))
        return 2;
    if (&in_section + 1 != __stop_named)
        return 3;
    if (count() != 1)
        return 4;
    if (&own == __start_named)
        return 5;
    return 0;
}
static_assert(!__builtin_constant_p(&own == __start_named));
static_assert(!__builtin_constant_p(&own == none));
