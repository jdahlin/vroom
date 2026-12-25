/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [class.access]/7, /8: base-specifiers and default arguments are checked from their class; what it has no access to is still refused */
class G {
    class S {};
    static const int p = 1;
};
class Sub : public G::S {};
template <class T> class Dependent : public T::S {};
Dependent<G> dependent;
struct F {
    template <class T> void f(T, int = T::p) {}
};
void call(F f, G g)
{
    f.f(g);
}
template <class T> struct Current {
    int change(char *);
    int f(int a) { return change(a); }
};
int g(Current<int> c)
{
    return c.f(1);
}
