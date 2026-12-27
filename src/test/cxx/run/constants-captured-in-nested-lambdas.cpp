/* vtest-expect exit=0
   [expr.prim.lambda.capture]/8: constexpr variables that references bind to in
   a lambda-expression, and again in the one around it: an internal error once
   the inner names were their captures (V8's incremental-marking.cc) */
template <class F> int called(F f) { return f(1); }
int read(const int &a) { return a; }
int run()
{
    constexpr int a = 10;
    return called([&](int i) {
        constexpr int b = 100;
        int inner = called([&](int j) { return read(a) + read(b) + j; });
        return inner + read(a) + i;
    });
}
int main() { return run() != 122; }
