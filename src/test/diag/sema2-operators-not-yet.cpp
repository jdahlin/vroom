/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2: the operators' operands the model has not yet: pointers of +, -
   and the comparisons, long double operands, comparisons of class
   operands (their rewritten candidates, [over.match.oper]/3.4) */
int *p;
int *a = p + 1;
bool b = p == p;
long double d;
long double e = d * 2;
long double f = -d;
struct S {
};
S s;
bool g = s == s;
bool h = s < s;
