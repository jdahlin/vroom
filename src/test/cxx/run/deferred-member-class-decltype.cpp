// Completing a deferred member class of a class template specialization
// during substitution or instantiation must clear substituting/instantiating
// so that a member function template's dependent trailing return type
// (decltype) is treated as a template declaration, not a dependent operand
// while instantiating or substituting.

template <bool B, class T = void>
struct enable_if {};
template <class T>
struct enable_if<true, T> {
    using type = T;
};
template <bool B, class T = void>
using enable_if_t = typename enable_if<B, T>::type;

template <class T>
struct is_lvalue_ref {
    static constexpr bool value = false;
};
template <class T>
struct is_lvalue_ref<T &> {
    static constexpr bool value = true;
};

namespace {

template <class Policy>
struct Traits {
    using key_type = typename Policy::key_type;

    struct ReturnKey {
        template <class Key, enable_if_t<is_lvalue_ref<Key>::value, int> = 0>
        static key_type &Impl(Key &&k, int)
        {
            return k;
        }

        template <class Key>
        static Key Impl(Key &&k, char)
        {
            return static_cast<Key &&>(k);
        }

        template <class Key, class... Args>
        auto operator()(Key &&k, const Args &...) const
            -> decltype(Impl(static_cast<Key &&>(k), 0))
        {
            return Impl(static_cast<Key &&>(k), 0);
        }
    };

    template <class P = Policy>
    static auto mutable_key(key_type &x) -> decltype(P::apply(ReturnKey{}, x))
    {
        return P::apply(ReturnKey{}, x);
    }

    template <class P = Policy>
    static auto rvalue_key(key_type x)
        -> decltype(P::apply(ReturnKey{}, static_cast<key_type &&>(x)))
    {
        return P::apply(ReturnKey{}, static_cast<key_type &&>(x));
    }
};

struct Policy {
    using key_type = int;
    template <class F, class T>
    static auto apply(F &&f, T &&x) -> decltype(f(static_cast<T &&>(x)))
    {
        return f(static_cast<T &&>(x));
    }
};

}  // namespace

int main()
{
    int x = 10;
    int &r = Traits<Policy>::mutable_key(x);
    r = 42;
    if (x != 42)
        return 1;
    if (Traits<Policy>::rvalue_key(7) != 7)
        return 2;
    return 0;
}
