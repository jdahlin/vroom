/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: [expr.call]/1 calls through a function lvalue or a prvalue of
   function pointer type: a pointer variable or parameter, a reference to
   a function,
   *p; [over.call.func]/1 a name in parentheses; [except.spec] a call
   through a pointer to a noexcept function is not potentially-throwing */
int twice(int x) { return 2 * x; }
int add(int a, int b) { return a + b; }
long widen(long x) noexcept { return x; }
int f(int) { return 1; }
int f(double) { return 2; }
int call(int (*g)(int)) { return g(1); }
int differs(int got, int want) { return got != want; }
int main()
{
    int (*p)(int) = twice;
    int (&r)(int, int) = add;
    long (*w)(long) noexcept = widen;
    int (*q)(int) = &twice;
    bool throwing = !noexcept(p(1));
    bool nothrow = noexcept(w(1));
    return differs(p(3), 6) + differs(r(1, 2), 3) + differs((*q)(4), 8) +
           differs((twice)(5), 10) + differs((p)(1), 2) + differs((f)(1.5), 2) +
           !throwing + !nothrow + differs(w(7), 7) + differs(call(twice), 2);
}
