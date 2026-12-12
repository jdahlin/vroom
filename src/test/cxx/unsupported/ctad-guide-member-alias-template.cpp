/* An implicit deduction guide ([over.match.class.deduct]/1.1) is the
   primary template's constructor, moved to namespace scope.  Its default
   template argument still names, unqualified, a sibling member alias
   template (libc++'s pair::_CheckArgsDep), which the guide's scope chain,
   no longer nested in the class, does not resolve. */
template <bool B, class T, class F> struct conditional { using type = F; };
template <class T, class F> struct conditional<true, T, F> {
    using type = T;
};

template <bool, class T = void> struct enable_if {};
template <class T> struct enable_if<true, T> { using type = T; };
template <bool B, class T = void>
using enable_if_t = typename enable_if<B, T>::type;

struct fail_tag {
    template <class U1, class U2>
    static constexpr bool is_pair_constructible()
    {
        return false;
    }
};

template <class T1, class T2>
struct pair {
    T1 first;
    T2 second;

    struct CheckArgs {
        template <class U1, class U2>
        static constexpr bool is_pair_constructible()
        {
            return true;
        }
    };

    template <bool MaybeEnable>
    using CheckArgsDep =
        typename conditional<MaybeEnable, CheckArgs, fail_tag>::type;

    template <bool Dummy = true,
             enable_if_t<CheckArgsDep<Dummy>::template is_pair_constructible<
                             T1 const &, T2 const &>(),
                         int> = 0>
    constexpr pair(T1 const &t1, T2 const &t2) : first(t1), second(t2) {}
};

int main()
{
    int a = 1, b = 2;
    auto p = pair{a, b}; // CTAD via braces: the implicit deduction guide
    return p.second;
}
