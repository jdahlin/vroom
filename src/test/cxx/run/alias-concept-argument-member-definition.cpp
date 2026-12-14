/* cxx-run-flags: -std=c++20 */
/* [temp.over.link]/5: an out-of-class member template definition whose
   return type is an alias template naming a concept-id of the template's
   own parameter matches its declaration (libstdc++'s ranges::destroy) */
template<bool B, typename T, typename F> struct cond { using type = T; };
template<bool> struct pick { template<typename T, typename> using type = T; };
template<> struct pick<false> { template<typename, typename U> using type = U; };
template<bool B, typename T, typename U>
using picked = typename pick<B>::template type<T, U>;
template<typename T> concept Always = true;
struct dangling {};
template<typename R> using A = typename cond<Always<R>, R *, dangling>::type;
template<typename R> using iter_t = R *;
template<typename R> using borrowed = picked<Always<R>, iter_t<R>, dangling>;

struct Fn {
    template<typename R> A<R> f(R &&r) const;
    template<typename R> constexpr borrowed<R> g(R &&r) const noexcept;
};
template<typename R> A<R> Fn::f(R &&) const { return nullptr; }
template<typename R> constexpr borrowed<R> Fn::g(R &&r) const noexcept
{
    return &r;
}

int main()
{
    Fn fn;
    if (fn.f(5) != nullptr)
        return 1;
    if (fn.g(5) == nullptr)
        return 2;
    return 0;
}
