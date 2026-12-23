/* cxx-run-flags: -std=c++20 -fsema2 */
/* [class.access]/6: a static data member's or a member variable template's type and initializer name what the class may use, at instantiation too */
template <int N, class D> class Inputs {
  protected:
    using Representations = int[N];
    using One = long;
    static const int limit = 4;
};
template <class D> class Binary : public Inputs<2, D> {
    using Base = Inputs<2, D>;

  public:
    static constexpr typename Base::Representations representations{1, 2};
    static const typename Base::One outside;
    static inline typename Base::One inside = Base::limit;
    template <int M> static constexpr typename Base::One more = Base::limit + M;
};
template <class D> const typename Binary<D>::Base::One Binary<D>::outside = 3 + Base::limit;
struct Add : Binary<Add> {};
int main()
{
    const int *r = Add::representations;
    const long *m = &Add::more<2>;
    return !(r[1] == 2 && Add::outside == 7 && Add::inside == 4 && *m == 6);
}
