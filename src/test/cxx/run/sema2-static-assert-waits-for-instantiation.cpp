/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.res]/8, CWG2518: a static_assert that fails in a template's
   definition waits for an instantiation; one never instantiated is no
   error */
template <class T> struct Primary {
    static_assert(false, "no primary");
};
template <class T> struct Primary<T *> {
    static constexpr int value = 3;
};
template <class T> void never()
{
    static_assert(1 == 2, "not instantiated");
}
template <class T> struct Holder {
    void never_used()
    {
        static_assert(false);
    }
    int used()
    {
        if constexpr (sizeof(T) == 0)
            static_assert(false);
        return 4;
    }
};

int main()
{
    auto unused = [](auto) {
        static_assert(false);
    };
    (void)unused;
    Holder<int> holder;
    return Primary<int *>::value + holder.used() - 7;
}
