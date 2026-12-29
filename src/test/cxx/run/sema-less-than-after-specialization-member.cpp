/* cxx-run-flags: -std=c++20 */
/* [temp.names]/3: in a template-argument-list, the < after a member of a
   specialization that no class declares as a template is the operator
   (Boost.Decimal: conditional_t<numeric_limits<T1>::digits10 <
   numeric_limits<sig_type>::digits10, T1, sig_type>) */
template <bool B, class T, class F> struct cond { using type = T; };
template <class T, class F> struct cond<false, T, F> { using type = F; };
template <bool B, class T, class F> using cond_t = typename cond<B, T, F>::type;
template <class T> struct lim { static const int digits10 = sizeof(T); };
struct D { using significand_type = long; };
template <class Target, class T1> auto f(T1 &c)
{
    using sig_type = typename Target::significand_type;
    using demoted = cond_t<lim<T1>::digits10 < lim<sig_type>::digits10, T1, sig_type>;
    return sizeof(demoted) + c;
}
int main() { int c = 0; return f<D>(c) != 4; }
