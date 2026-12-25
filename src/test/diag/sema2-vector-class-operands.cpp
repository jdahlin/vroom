/* diag-vxx-flags: -std=c++20 -fsema2 -Wno-unused-value */
/* [impl.clang]: conditional and unary operators of classes that convert to
   vector types, and the common type of two vectors.  The lines are clang's. */
typedef char v16c __attribute__((vector_size(16)));
typedef long long v2l __attribute__((vector_size(16)));
typedef char e16c __attribute__((ext_vector_type(16)));
typedef long long e2l __attribute__((ext_vector_type(2)));
template <class T> struct to { operator T() const; };
to<v16c> tv; to<e16c> te; to<v2l> tl; to<e2l> tel;
extern bool c; v16c vv; e16c ee; v2l vl; e2l el;
template <class T, class U> constexpr bool same = false; template <class T> constexpr bool same<T, T> = true;
static_assert(same<decltype(c ? tv : te), v16c>);
static_assert(same<decltype(c ? tv : te), e16c>);
static_assert(same<decltype(c ? tel : tl), v2l>);
static_assert(same<decltype(c ? tel : tl), e2l>);
static_assert(same<decltype(c ? tv : tl), v16c>);
static_assert(same<decltype(c ? tv : tl), v2l>);
static_assert(same<decltype(c ? te : tel), e16c>);
static_assert(same<decltype(c ? te : tel), e2l>);
static_assert(same<decltype(c ? el : ee), e2l>);
static_assert(same<decltype(c ? ee : el), e16c>);
static_assert(same<decltype(+tv), v16c>);
static_assert(same<decltype(~te), e16c>);
static_assert(same<decltype(c ? tv : vv), v16c>);
static_assert(same<decltype(c ? tv : tv), to<v16c>>);

typedef int e2i __attribute__((ext_vector_type(2)));
typedef int v2i __attribute__((vector_size(8)));
extern e2i small; extern v2i half;
void f()
{
    (void)(!tv);
    (void)(c ? tv : 1);
    (void)(c ? ee : small);
    (void)(c ? vv : half);
}
