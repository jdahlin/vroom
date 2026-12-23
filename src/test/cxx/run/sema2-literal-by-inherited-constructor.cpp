/* cxx-run-flags: -std=c++20 -fsema2 */
/* [basic.types]/10.5.2: a class whose only constexpr constructor is one it
   inherits, through two bases, is a literal type */
template <class T> struct Storage {
    union {
        char none;
        T value;
    };
    bool held;
    constexpr Storage() : none(0), held(false)
    {
    }
};

template <class T> struct Middle : Storage<T> {
    using Storage<T>::Storage;
};

template <class T> struct Holder : Middle<T> {
    using Middle<T>::Middle;
};

struct Plain {
    int kept{};
    Plain() = default;
    explicit Plain(int n) : kept(n)
    {
    }
    static constexpr Holder<Plain> none()
    {
        return {};
    }
};

static_assert(__is_literal_type(Holder<int>));

int main()
{
    return Plain::none().held;
}
