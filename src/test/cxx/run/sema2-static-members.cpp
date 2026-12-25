/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: [class.static] static members: static member functions called as
   X::f(), unqualified in a member and through an object; static data
   members declared in the class and defined out of it, a const integral
   one initialized in the class, a constexpr one */
struct Counter {
    static int count;
    static const int step = 2;
    static constexpr int limit = 100;
    int own;
    static int next() { count = count + step; return count; }
    static int twice(int v);
    int bump() { own = next(); return own; }
};
int Counter::count = 1;
int Counter::twice(int v) { return v * 2; }
namespace ns {
struct S {
    static long total;
    static void add(long v) { total = total + v; }
};
long S::total;
}
int main()
{
    Counter c;
    Counter::next();               /* 3 */
    c.bump();                      /* 5 */
    int a = c.next();              /* 7 */
    ns::S::add(4);
    ns::S::add(5);
    return (a - 7) + (c.own - 5) * 2 + (Counter::twice(Counter::count) - 14) * 4 +
           (int(ns::S::total) - 9) * 8 + (Counter::limit - 100) * 16 +
           (Counter::step - 2) * 32;
}
