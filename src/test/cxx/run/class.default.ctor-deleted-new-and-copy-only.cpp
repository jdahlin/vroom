// [class.default.ctor]/1, /2: X(const X&) = default is a user-declared
// constructor, so X has no default constructor, and a class with such a
// member has a deleted one; a new that would call a deleted default
// constructor is no valid expression ([dcl.fct.def.delete]/2)
extern "C" int printf(const char *, ...);

struct K { K(const K &) = default; int x; };
struct Holds { K k; };
struct NoD { NoD(int); };
struct Derived : NoD {};
struct Ref { int &r; };
struct Const { const int c; };

template <class T> auto make(int) -> decltype(new T(), 1);
template <class T> char make(...);
template <class T> auto make_default(int) -> decltype(new T, 1);
template <class T> char make_default(...);

static_assert(!__is_constructible(K), "K");
static_assert(!__is_constructible(Holds), "Holds");
static_assert(sizeof(make<K>(0)) == 1, "new K()");
static_assert(sizeof(make<Holds>(0)) == 1, "new Holds()");
static_assert(sizeof(make<Derived>(0)) == 1, "new Derived()");
static_assert(sizeof(make<Ref>(0)) == 1, "new Ref()");
static_assert(sizeof(make<Const>(0)) == 1, "new Const()");
static_assert(sizeof(make_default<Derived>(0)) == 1, "new Derived");
static_assert(sizeof(make_default<Const>(0)) == 1, "new Const");
static_assert(sizeof(make<int>(0)) == sizeof(int), "new int()");

int main()
{
    int i = 7;
    Ref *r = new Ref{i};
    printf("%d %d\n", r->r, (int)sizeof(make<K>(0)));
    delete r;
}
