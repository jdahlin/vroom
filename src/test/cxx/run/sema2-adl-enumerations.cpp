/* cxx-run-flags: -std=c++20 -fsema2 */
/* [basic.lookup.argdep]/2: an enumeration's namespace is associated, and
   so is every inline namespace around a class's, transitively;
   [over.ics.rank]/4.2: a fixed enumeration promotes better to its
   underlying type than to the promoted one. */
namespace N {
enum E { a };
int f(E *) { return 1; }
inline namespace A {
inline namespace B {
struct S { int x; };
}
}
int g(S *) { return 1; }
}
int f(void *) { return 2; }
int g(void *) { return 2; }
N::E e;
N::A::B::S s;

enum F : unsigned char { b };
int h(unsigned char) { return 1; }
int h(int) { return 2; }
enum G { c };
int k(long) { return 2; }
int k(int) { return 1; }

/* (each wrong choice sets its own bit of the exit status) */
int main()
{
    return (f(&e) != 1) + 2 * (g(&s) != 1) + 4 * (h(b) != 1) +
           8 * (k(c) != 1);
}
