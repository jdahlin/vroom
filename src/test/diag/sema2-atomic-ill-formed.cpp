/* diag-vxx-flags: -ferror-limit=0 -std=c++20  */
/* [ext:clang_atomic]: what _Atomic(T) and the atomic builtins do not take,
   clang's errors and warnings of each */
struct NT {
    NT(const NT &);
};
struct Incomplete;
struct S {
    int a, b;
};
_Atomic(int[3]) array;
_Atomic(void()) function;
_Atomic(int &) reference;
_Atomic(const int) qualified;
_Atomic(_Atomic(int)) twice;
_Atomic(NT) copied;
_Atomic(Incomplete) incomplete;

typedef _Atomic(int) AI;
typedef _Atomic(S) AS;

void values(AS s, AI a, _Atomic(int *) p, _Atomic(bool) b)
{
    int member = s.a;
    AI braced{a};
    AS listed = {1, 2};
    p += 1.5;
    ++b;
    bool same = s == s;
}

void builtins(int *i, const _Atomic(int) *ci, float *f, NT *nt, int order)
{
    __c11_atomic_load(i, 5);
    __c11_atomic_store(ci, 1, 5);
    __atomic_load(nt, nt, 5);
    __sync_fetch_and_add(f, 1);
    __atomic_load_n(i, 3);
    __atomic_store_n(i, 1, 2);
    __atomic_load_n(i, order);
}

/* the class that holds an _Atomic class: its copy and move constructors are
   not deleted (the traits say they exist), their definition is ill-formed */
struct Holds {
    _Atomic(S) held;
};
struct Around {
    Holds two[2];
};
struct Holds2 {
    _Atomic(S) held;
    Holds2() = default;
    Holds2(const Holds2 &) = default;
};
static_assert(__is_trivially_constructible(Holds, const Holds &));
static_assert(__is_trivially_constructible(Around, Around &&));
static_assert(__is_trivially_copyable(Holds));

void holds(Holds &a, Around &r, Holds2 &b)
{
    a = a;
    Holds copy = a;
    Holds moved(static_cast<Holds &&>(a));
    Around copies = r;
    Holds2 written = b;
}

/* [expr.ref], [impl.clang]: the calls' argument counts in clang's words; a
   member of an _Atomic(int) names int */
void counts(AI *a, int *i)
{
    __c11_atomic_store(a, 1);
    __c11_atomic_load();
    __atomic_add_fetch(i, 1, 5, 5);
    __sync_fetch_and_add(i);
    __sync_fetch_and_add();
    a->x;
}
