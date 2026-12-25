/* cxx-run-flags: -std=c++20 -fsema2 */
// [temp.inst]/3: the default member initializers of a specialization's nested class are instantiated when needed, so
// it is default constructible before the class around it is complete (it was not, and std::generator needs it).
template <class T> constexpr bool constructible = __is_constructible(T);
template <class T> struct Stack {
    static_assert(constructible<T>);
    T top;
};
template <class Y> struct Generator {
    struct Inner {
        struct Entry {
            Generator *of;
            Y *value = nullptr;
            int number = 3;
        };
        Stack<Entry> stack;
        static_assert(__is_constructible(Entry));
    };
    Inner inner;
};

int main()
{
    Generator<int> generator{};
    return generator.inner.stack.top.number != 3 || generator.inner.stack.top.value;
}
