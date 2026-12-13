// [expr.mptr.oper]: a pointer to member function passed by value and called while a local with a destructor is live (the Microsoft target once sized it 8 bytes in sema and built 16)
struct P { int a = 1; int one() { return 5; } int run(int (P::*alt)()); };
struct T { P &p; ~T() { p.a--; } };
int P::run(int (P::*alt)())
{
    T t{*this};
    int n = (this->*alt)();
    return n;
}
int main() { P p; int r = p.run(&P::one); return (r == 5 && p.a == 0) ? 0 : 3; }
