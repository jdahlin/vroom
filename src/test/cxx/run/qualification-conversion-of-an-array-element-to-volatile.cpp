/* cxx-run-flags: -std=c++20 */
// [conv.qual]/3: an array and its element are one level of the
// cv-decomposition, so adding volatile below an array needs no const
// (boost smart_ptr sp_convertible<X[3], volatile X[3]>).
struct X {};
static_assert(__is_convertible(X*, volatile X*));
static_assert(__is_convertible(X(*)[3], const X(*)[3]));
static_assert(__is_convertible(X(*)[3], volatile X(*)[3]));
static_assert(__is_convertible(X(*)[3], const volatile X(*)[3]));
static_assert(__is_convertible(int(*)[3], volatile int(*)[3]));
static_assert(__is_convertible(X(*)[], volatile X(*)[]));
static_assert(__is_convertible(X*(*), volatile X* const*));
int main() { return 0; }
static_assert(!__is_convertible(X(*)[3][2], volatile X(*)[3][3]));
static_assert(!__is_convertible(X*(*), volatile X**));
