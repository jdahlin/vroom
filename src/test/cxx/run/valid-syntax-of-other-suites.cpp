/* Forms GCC's and clang's own tests use and v++'s parser refused: typeof of a
   unary-expression (Parser/cxx-typeof.cpp), GNU attributes after a
   using-directive (lookup/strong-using.C), __final
   (Parser/gcc-__final-compatibility.cpp), a lambda's `-> T` after its
   requires-clause (cpp23/lambda-specifiers2.C), attributes before a statement
   and before a later declarator (ext/attrib62.C), sizeof (T){...}
   (ext/sizeof-complit.C), (T())++ (other/operator3.C), a declarator that a
   template-id makes an expression (warn/Wvexing-parse.C). */
int object = 7;
__typeof__ object copy = object;
__typeof__(object) other = 1;
static_assert(__is_same(decltype(copy), int));

namespace inner {
int from_inner = 2;
}
using namespace inner __attribute__((strong));

struct Last __final {
    int value;
};
static_assert(__is_final(Last));
struct Base {
    virtual int f()
    {
        return 1;
    }
};
struct Derived : Base {
    int f() __final
    {
        return 2;
    }
};

struct Pair {
    int a, b;
};
static_assert(sizeof(struct Pair){1, 2} == sizeof(Pair));

static int increments;
struct Counts {
    void operator++(int)
    {
        increments++;
    }
};

template <int N> int value()
{
    return N;
}
static int made;
struct Made {
    Made(int n)
    {
        made += n;
    }
};

int one, __attribute__((aligned(32))) two;
static_assert(__alignof__(two) == 32);
template <class T> struct Members {
    T a, __attribute__((unused)) b;
};

/* a function declared by a typedef of its type */
struct Called {
    typedef int function();
    function operator();
    function operator+;
};
int Called::operator()()
{
    return 5;
}
int Called::operator+()
{
    return 6;
}

/* the language named by any string-literal of its value */
extern R"(C++)" {
int in_cxx;
}

int main()
{
    if (copy != 7 || other != 1 || from_inner != 2)
        return 1;
    Derived derived;
    Base &base = derived;
    if (base.f() != 2)
        return 2;
    (Counts())++;
    (Counts())++, increments++;
    if (increments != 3)
        return 3;
    Made(value<4>());
    if (made != 4)
        return 4;
    auto twice = []<class T>(T x)
        requires(sizeof(T) > 1)
    { return x * 2; };
    auto typed = []<class T> requires(sizeof(T) > 1) -> long { return sizeof(T); };
    static_assert(sizeof(typed.operator()<int>()) == sizeof(long));
    if (twice(4) != 8 || typed.operator()<int>() != 4)
        return 5;
    int c = 1, __attribute__((unused)) *d = &c;
    if (*d != 1)
        return 6;
    [[gnu::noinline]] c = value<9>();
    __attribute__((always_inline)) c += value<1>();
    if (c != 10)
        return 7;
    Called called;
    if (called() != 5 || +called != 6)
        return 8;
    return in_cxx;
}
