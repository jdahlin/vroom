/* [class.mem]/6: a noexcept-specifier is a complete-class context: before
   C++20 the name of a member template declared later is still a template
   there (libstdc++'s allocator_traits::construct) */
template<bool B, typename T> struct enable { using type = T; };
template<typename A> struct Traits {
    template<typename T, typename... Args>
    static typename enable<sizeof(T) != 0, int>::type
    construct(A &, T *, Args &&...) noexcept(nothrow<T, Args...>())
    {
        return 4;
    }

private:
    template<typename T, typename... Args>
    static constexpr bool nothrow(A * = nullptr, T * = nullptr)
    {
        return true;
    }
};

int main()
{
    int a = 0;
    int x = 0;
    return Traits<int>::construct(a, &x) == 4 &&
                   noexcept(Traits<int>::construct(a, &x))
               ? 0
               : 1;
}
