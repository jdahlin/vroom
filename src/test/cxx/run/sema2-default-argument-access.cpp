/* cxx-run-flags: -std=c++20 -fsema2 */
/* [class.access]/8: a default argument's names are used from where it is declared, not from the call */
template <class T> class Scope {
  protected:
    enum Type : unsigned char { expression, maybe };
    static const int limit = 5;

  public:
    using ScopeType = Type;
    Type type;
    Scope(Type t) : type(t) {}
};
template <class T> struct Parsing : Scope<T> {
    using S = Scope<T>;
    explicit Parsing(int, typename S::ScopeType t = S::maybe) : S(t) {}
    int f(int a, int b = S::limit) { return a + b; }
    struct Inner {
        int v;
        Inner(int a = S::limit) : v(a) {}
    };
};
template <class T> class Own {
    static const int p = 3;

  public:
    int f(int s = p) { return s; }
    friend int g(Own, int s = p) { return s; }
};
int main()
{
    Parsing<int> p(1);
    Parsing<int>::Inner i;
    Own<int> o;
    return !(p.type == 1 && p.f(2) == 7 && i.v == 5 && o.f() == 3 && g(o) == 3);
}
