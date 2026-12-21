/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: [dcl.fct.def.delete] a deleted function takes part in overload
   resolution and has no symbol; a call that chooses another is fine,
   and its parameters' classes may be incomplete */
struct Incomplete;
Incomplete make(Incomplete) = delete;
int f(int) { return 1; }
int f(double) = delete;
struct S {
    int m(int) { return 2; }
    int m(double) = delete;
};
int main()
{
    S s;
    return f(1) + s.m(3) - 3;
}
