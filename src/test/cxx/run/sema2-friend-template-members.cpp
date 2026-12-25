/* cxx-run-flags: -std=c++20 -fsema2 */
/* friend templates naming a namespace's and a class's function template in a
   class template: each specialization's friends ([temp.friend]) */
namespace detail {
template <class Box> int peek(const Box &b);
template <int N, class Box> int scaled(Box &&b) noexcept;
}
template <class... Args> auto make(Args &...args) noexcept;

struct Tool {
    template <class Box> static int poke(const Box &b) { return b.secret; }
};

template <class Context> class Box
{
    int secret = 5;
    Box() = default;

    template <class B> friend int detail::peek(const B &);

    template <int N, class B> friend int detail::scaled(B &&) noexcept;

    template <class... Args> friend auto ::make(Args &...) noexcept;

    template <class B> friend int Tool::poke(const B &);

  public:
    static Box get() { return Box(); }
    int value() const { return secret; }
};

namespace detail {
template <class Box> int peek(const Box &b) { return b.secret; }
template <int N, class Box> int scaled(Box &&b) noexcept { return b.secret * N; }
}

template <class... Args> auto make(Args &...args) noexcept
{
    Box<int> made;
    made.secret = (0 + ... + args);
    return made;
}

int main()
{
    Box<int> a = Box<int>::get();
    Box<char> b = Box<char>::get();
    if (detail::peek(a) != 5 || detail::peek(b) != 5)
        return 1;
    if (detail::scaled<3>(a) != 15)
        return 2;
    if (Tool::poke(b) != 5)
        return 3;
    int x = 2, y = 4;
    if (make(x, y).value() != 6)
        return 4;
    return 0;
}
