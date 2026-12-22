/* diag-vxx-flags: -std=c++20 -fsema2 */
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
