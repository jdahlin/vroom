/* cxx-run-flags: -std=c++20  -Wall -Werror */
/* -W groups that clang's table documents are known by their own names (doctest.h ignores the
   first around its registrations, which was "unknown warning group" and an error here) */
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wglobal-constructors"
#pragma GCC diagnostic ignored "-Wmissing-designated-field-initializers"
#pragma GCC diagnostic ignored "-Wunnecessary-virtual-specifier"
#pragma GCC diagnostic ignored "-Wunique-object-duplication"
static int one()
{
    return 1;
}
static int registered = one();
#pragma GCC diagnostic pop

int main()
{
    return registered - 1;
}
