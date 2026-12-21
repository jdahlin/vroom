/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: [temp.inst]/2: a class template specialization is instantiated
   only where its completeness matters (review on #1514): an extern
   declaration, a null pointer or an identity conversion to a pointer to
   it, a trait that reads no definition (__is_class) leave it unbegun, so
   an explicit specialization may follow; pointer arithmetic, which needs
   its size, instantiates it */
template <class T> struct A {};
extern A<int> declared;
template <> struct A<int> {
    int x;
};

template <class T> struct P {};
int takes(P<int> *) { return 1; }
int null_argument() { return takes(nullptr); }
int same_pointer(P<int> *p) { return (takes)(p); }
template <> struct P<int> {
    int y;
};

template <class T> struct Q {};
static_assert(__is_class(Q<int>));
template <> struct Q<int> {
    int z;
};

template <class T> struct S {
    T s;
};
S<int> *next(S<int> *p) { return p + 1; }
int first(S<int> *p) { return p[0].s; }
S<int> *advanced(S<int> *p) { return ++p; }
long apart(S<int> *p, S<int> *q) { return p - q; }

int main()
{
    int wrong = 0;
    A<int> a{4};
    wrong += a.x != 4;
    P<int> p{2};
    wrong += null_argument() + same_pointer(&p) != 2 || p.y != 2;
    Q<int> q{3};
    wrong += q.z != 3;
    S<int> s{5};
    wrong += first(&s) != 5;
    wrong += apart(next(&s), &s) != 1 || apart(advanced(&s), &s) != 1;
    return wrong;
}
