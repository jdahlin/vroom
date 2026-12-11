/* cxx-run-flags: -std=c++98 */
/* [dcl.fct.default]/9, CWG2082: an earlier parameter named in an
   unevaluated operand of a default argument is that parameter, not a
   namespace-scope name it hides. */
extern "C" int printf(const char *, ...);
char c;
int f(double c, int n = sizeof(c)) { return n; }
int main()
{
    printf("%d\n", f(1.0));
    return f(1.0) == sizeof(double) ? 0 : 1;
}
