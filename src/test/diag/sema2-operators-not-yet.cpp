/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2: the operators' operands the model has not yet:
   comparisons of class operands (their rewritten candidates,
   [over.match.oper]/3.4) */
struct S {
};
S s;
bool g = s == s;
bool h = s < s;
