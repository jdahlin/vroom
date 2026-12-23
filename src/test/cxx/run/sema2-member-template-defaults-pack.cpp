/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.dep.type]/1: a member template of the current instantiation named
   with a pack expansion has the specialization's default arguments */
template <class U> struct Plain {
    using type = U;
};

template <class K> struct Table {
    template <class U, class D = typename Plain<U>::type, class = K>
    static constexpr bool is_key = false;
    template <class U> static constexpr bool is_key<U, U, K> = true;
    template <class U, class D = K> struct Held {
        static constexpr int size = sizeof(D);
    };

    template <class... A> int variable(A &&...)
    {
        if constexpr (is_key<A...>)
            return 1;
        return 2;
    }
    template <class... A> int member(A &&...)
    {
        return Held<A...>::size;
    }
};

int main()
{
    Table<char> table;
    return table.variable(1) != 1 || table.variable('a') != 1 ||
           table.member(1) != 1;
}
