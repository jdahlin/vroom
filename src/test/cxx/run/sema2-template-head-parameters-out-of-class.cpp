/* [temp.local]/8: in a member's definition outside its class template the
   names of the head's own parameters are used, those of the class's
   definition are not visible */
/* cxx-run-flags: -std=c++20 */
constexpr int Wrap = 7;
template <int Wrap> struct Layout {
    template <class E> class mapping;
    template <class E> class other;
    struct Nested;
    int local();
};
template <int Argument>
template <class E>
class Layout<Argument>::mapping
{
  public:
    static constexpr int Wrap = Argument;
};
template <int Argument>
template <class E>
class Layout<Argument>::other
{
  public:
    static constexpr int seen = Wrap;
};
template <int A> struct Layout<A>::Nested {
    int Wrap = A;
};
template <int A> int Layout<A>::local()
{
    int Wrap = A + 1;
    return Wrap;
}
static_assert(Layout<3>::mapping<int>::Wrap == 3);
static_assert(Layout<3>::other<int>::seen == 7);
int main()
{
    Layout<3>::Nested n;
    if (n.Wrap != 3 || Layout<4>().local() != 5)
        return 1;
    return 0;
}
