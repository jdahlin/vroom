/* cxx-run-flags: -std=c++20 -fsema2 */
/* [namespace.udecl]/3: a using-declarator in a class template may name a
   class that only its dependent base derives from */
struct Result {
    int type = 5;
    int code() const
    {
        return 2;
    }
};

template <class T> struct Value : Result {
    T value{};
};

template <class T> struct Basic : Value<T> {
    int sum() const
    {
        return type * 10 + code();
    }
    using Result::type;
    using Result::code;
};

int main()
{
    Basic<int> b;
    b.type = 7;
    return b.sum() + b.type + b.code() - 81;
}
