// [temp.alias]/2, [abi:expressions]: an alias template's specialization as
// the qualifier of a dependent value in a return type, one of whose
// arguments is a member alias template (a template template argument), is
// mangled as written: sr 11is_detected I N <class> 8has_swap E T_ E
// (LLVM's HashBuilder::adjustForEndiannessAndAdd,
// enable_if_t<is_detected<HasByteSwapT, T>::value, ...>).

template <bool B, class T = void> struct enable_if {};
template <class T> struct enable_if<true, T> {
    using type = T;
};
template <class T> T &&declval();
template <class...> using void_t = void;
struct true_type {
    static constexpr bool value = true;
};
struct false_type {
    static constexpr bool value = false;
};
template <class, template <class...> class Op, class... A> struct detector {
    using value_t = false_type;
};
template <template <class...> class Op, class... A>
struct detector<void_t<Op<A...>>, Op, A...> {
    using value_t = true_type;
};
template <template <class...> class Op, class... A>
using is_detected = typename detector<void, Op, A...>::value_t;

inline int swap(int v) { return v + 1; }

template <class H> struct builder {
    int sum = 0;
    template <class T> builder &add(T v) { return adjust(v); }

  private:
    template <class T> using has_swap = decltype(swap(declval<T &>()));
    template <class T>
    typename enable_if<is_detected<has_swap, T>::value, builder &>::type
    adjust(const T &v)
    {
        sum += swap(v);
        return *this;
    }
};

int main()
{
    builder<char> b;
    b.add(4);
    return b.sum != 5;
}
