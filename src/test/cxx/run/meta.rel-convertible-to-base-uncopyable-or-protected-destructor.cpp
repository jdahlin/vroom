// [meta.rel]/5, [stmt.return]/3, [dcl.init]/17.6.2: From is convertible to
// a class To only when the return of declval<From>() copies it: a derived
// object is copied by the base's constructors (a deleted copy constructor
// makes it false), and the returned object's destructor is potentially
// invoked (a protected one makes it false).  LLVM's concat_iterator returns
// GlobalValue & instead of a GlobalValue copy by this test.

struct Value {
    Value(const Value &) = delete;
    int kind;

  protected:
    Value(int k) : kind(k) {}
    ~Value() {}
};
struct GlobalValue : Value {
  protected:
    GlobalValue(int k) : Value(k) {}
    ~GlobalValue() {}
};
struct Function : GlobalValue {
    Function() : GlobalValue(7) {}
};

struct Protected {
  protected:
    ~Protected() {}
};
struct Open : Protected {};
struct A {
    int x = 3;
};
struct B : A {};

template <bool C, class T, class F> struct conditional {
    using type = F;
};
template <class T, class F> struct conditional<true, T, F> {
    using type = T;
};

/* by value when convertible, by reference otherwise, as concat_iterator */
template <class Value, class From>
using reference_type =
    typename conditional<__is_convertible(From, Value), Value, Value &>::type;

static_assert(!__is_convertible(Function &, GlobalValue), "deleted copy");
static_assert(!__is_convertible_to(Function &, GlobalValue), "deleted copy");
static_assert(!__is_convertible(Open &, Protected), "protected destructor");
static_assert(!__is_convertible(Protected &, Protected), "protected destructor");
static_assert(__is_convertible(Open &, Protected &), "a reference");
static_assert(__is_convertible(B &, A), "a copy of the base");

template <class T> int kind_of(T &v) { return v.kind; }

int main()
{
    Function f;
    reference_type<GlobalValue, Function &> g = f;
    B b;
    b.x = 5;
    reference_type<A, B &> a = b;
    b.x = 6;
    if (kind_of(g) != 7 || a.x != 5)
        return 1;
    return 0;
}
