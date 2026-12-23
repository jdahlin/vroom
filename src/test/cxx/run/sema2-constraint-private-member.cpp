/* cxx-run-flags: -std=c++20 -fsema2 */
/* [class.access]/1: a member's trailing requires-clause may name the
   class's private members, wherever its satisfaction is asked (libstdc++'s
   std::pair does) */

template <class T> class Box {
    template <class U> static constexpr bool accepts()
    {
        return __is_constructible(T, U);
    }

  public:
    Box()
    {
    }
    Box(const T &x) requires(accepts<const T &>()) : held(x)
    {
    }
    T held{};
};

int main()
{
    Box<int> box(1);
    return box.held - 1;
}
