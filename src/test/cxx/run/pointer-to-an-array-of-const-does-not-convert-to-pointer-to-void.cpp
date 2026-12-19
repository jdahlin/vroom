/* cxx-run-flags: -std=c++20 */
// [conv.ptr]/2: the qualifiers of an array are its elements', so const X (*)[]
// is a pointer to const and does not convert to void * (boost smart_ptr
// sp_convertible<const X[], void>).
struct X {};
static_assert(!__is_convertible(const X(*)[], void *));
static_assert(!__is_convertible(volatile X(*)[3], void *));
static_assert(!__is_convertible(const X(*)[3], volatile void *));
static_assert(__is_convertible(const X(*)[3], const void *));
static_assert(__is_convertible(X(*)[3], const void *));
static_assert(__is_convertible(X(*)[3], void *));
static_assert(!__is_convertible(const int(*)[3], void *));
int main() { return 0; }
