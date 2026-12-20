/* cxx-run-flags: -std=c++20 -fsema2 */
/* cxx-run-units: sema2-const-constants-other.cpp */
/* sema2: constants through const variables ([expr.const]/3, /4: a
   non-volatile const integral variable initialized by a constant
   expression is usable in constant expressions) and a constexpr
   definition of a variable first declared extern ([dcl.constexpr]/10:
   const, keeping its external linkage, so x is defined for the other
   unit).  global is initialized statically from m, which is n, which is
   x: 7, read in the other unit. */
extern const int x;
constexpr int x = 7;
const int n = x;
constexpr int m = n;
int global = m;
int read_global();
int main()
{
    return read_global();
}
