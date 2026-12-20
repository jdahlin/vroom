/* cxx-run-flags: -std=c++20 -fsema2 */
/* cxx-run-units: sema2-parameter-cv-other.cpp */
/* sema2: [dcl.fct]/5, a parameter's top-level cv-qualifiers are not
   part of the function's type: `second` is declared here with int
   parameters and defined in the other unit with const and volatile
   ones, which links only if both mangle as _Z6secondii; `first` is
   defined with a const parameter it reads.  Exit status 9. */
int second(int a, int b);
int first(const int a)
{
    return a;
}
int main()
{
    return second(first(1), 9);
}
