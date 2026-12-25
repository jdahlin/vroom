/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [impl.clang]: C11's fetch-and-add of a pointer counts elements, so the
   pointee must be complete; GNU's counts bytes */
struct S;
S *incomplete(_Atomic(S *) * p) { return __c11_atomic_fetch_add(p, 1, 5); }
void *nothing(_Atomic(void *) * p) { return __c11_atomic_fetch_sub(p, 1, 5); }
S *bytes(S **p) { return __atomic_fetch_add(p, 1, 5); }
void *void_bytes(void **p) { return __atomic_fetch_add(p, 1, 5); }
template <class T> struct Made {
    T t;
};
Made<int> *made(_Atomic(Made<int> *) * p)
{
    return __c11_atomic_fetch_add(p, 1, 5);
}
