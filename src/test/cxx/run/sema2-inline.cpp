/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: [dcl.inline] inline functions declared at namespace scope, in
   a class and redeclared inline, and inline variables at namespace scope
   and as static data members ([class.static.data]/4): each emitted weak,
   in a COMDAT group of its own ([abi:vague]), a function only when
   used */
inline int twice(int x) { return x + x; }
inline int unused(int x) { return x; }
int thrice(int x);
inline int thrice(int x) { return x * 3; }
struct Box {
    inline static int count = 4;
    inline int get() const;
    int v;
};
inline int Box::get() const { return v + count; }
inline int counter = 7;
inline int zeroed;
namespace ns {
inline long big = 5;
}
int main()
{
    Box b;
    b.v = 2;
    counter = counter + 1;
    return (twice(3) - 6) + (thrice(2) - 6) * 2 + (b.get() - 6) * 4 +
           (counter - 8) * 8 + zeroed * 16 + (static_cast<int>(ns::big) - 5) * 32;
}
