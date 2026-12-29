/* cxx-run-flags: -std=c++20 */
/* [temp.names]/3: in a template-argument-list, the < after a template-id
   is the operator (Boost.Decimal: conditional_t<decimal_val_v<D> < 64, ...>) */
template <bool B, class T, class F> struct cond { using type = T; };
template <class T, class F> struct cond<false, T, F> { using type = F; };
template <bool B, class T, class F> using cond_t = typename cond<B, T, F>::type;
template <class T> constexpr int bits = sizeof(T) * 8;
template <class D> int f()
{
    using comp = cond_t<bits<D> < 64, int, long>;
    return sizeof(comp);
}
int main() { return f<int>() != 4 || f<long long>() != sizeof(long); }
