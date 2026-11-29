/* [impl.clang]: a member alias-declaration of the class template named in
   a requires-clause is mangled as what it names in the template's
   parameters */
using np = decltype(nullptr);
template <bool B, class T = void> struct enable_if { using type = T; };
template <class T> struct enable_if<false, T> {};
template <bool B, class T = void> using enable_if_t = typename enable_if<B, T>::type;
template <bool B, class T, class F> struct cond { using type = T; };
template <class T, class F> struct cond<false, T, F> { using type = F; };
template <bool B, class T, class F> using cond_t = typename cond<B, T, F>::type;
template <class T> struct rref { using type = T &&; };
template <class T, class A> struct Same { static constexpr bool value = true; };
template <class T> struct AddCR { using type = const T &; };
template <class T> using AddCRT = typename AddCR<T>::type;
template <class T, class Alloc, np Dummy = nullptr>
using Pref = typename cond_t<Same<T, enable_if_t<!static_cast<bool>(Dummy), Alloc>>::value,
    AddCR<T>, rref<T>>::type;
template <class T> struct LB { static constexpr bool value = false; };
struct Pol { using init_type = int; };
template <class P> struct Traits { using init_type = typename P::init_type; };
template <class Policy, class... Params> struct set {
    using PT = Traits<Policy>;
    using T = int;
    template <class U> using IsLB = cond_t<false, int, LB<U>>;
    public:
    using init_type = typename PT::init_type;
    template <np Dummy = nullptr> int insert(Pref<init_type, char, Dummy> v) requires(!IsLB<init_type>::value) { return v; }
};
int main() { set<Pol> s; return s.insert(1) != 1; }
