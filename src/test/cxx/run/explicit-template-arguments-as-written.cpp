/* cxx-run-flags: -std=c++20 */
/* [temp.arg.explicit], [temp.over]: a qualified call whose explicit arguments fit no template is an error only where it is
   instantiated; explicit pack arguments keep their reference type; a default argument may be an overloaded name */
enum class Mode { A, B };
namespace library
{
template <class M, class D, class U> D serialize(U *) { return D(); }
template <class T> bool valid(const T &) { return true; }
}
class Time
{
  public:
    using View = int;
    template <Mode mode, class U> static int serialized(U *u) { return library::serialize<Time::View, int, mode>(u); }
    template <class U> static int serialized(U *u) { return library::serialize<Time::View, int>(u) + 1; }
};
template <class... A> unsigned hash(const A &...a) { return (0 + ... + sizeof(a)); }
template <class A> unsigned one(const A &) { return 1; }
template <class T, bool (*Validator)(const T &) = library::valid> struct Queue {
    bool operator()(const T &t) const { return Validator(t); }
};
template <class T, class V = Queue<T>> struct Safe {
    V v;
    bool check(const T &t) { return v(t); }
};
int main()
{
    int i = 0;
    unsigned (*p)(const int &) = one<const int &>;
    unsigned (*q)(const int &, const char &) = hash<const int &, char>;
    unsigned (*r)(const int &, const char &, const long &) = hash<const int &, const char &>;
    Safe<int> s;
    if (Time::serialized(&i) != 1 || !s.check(1))
        return 1;
    return p(1) + q(1, 'c') + r(1, 'c', 2) != 1 + 5 + 5 + sizeof(long);
}
