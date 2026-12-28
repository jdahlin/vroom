/* [over.match.class.deduct]/1: the guides of a class's constructors name its
   private members as the constructors do; [temp.deduct.call]/4: a class is
   completed for its bases only where the parameter is a class */
/* cxx-run-flags: -std=c++20 */
template <class E> class Mapping
{
    using Index = typename E::Index;
    static constexpr int rank = E::rank;

  public:
    int made;
    Mapping(const E &, Index) : made(1) {}
    template <class O> Mapping(const E &, O, int (&)[rank]) : made(2) {}
};
struct Extents {
    using Index = int;
    static constexpr int rank = 1;
};
struct Incomplete;
template <class T> struct Holder {
    T value;
};
template <class T> int pointed(T *) { return 1; }
int main()
{
    int one[1];
    Mapping a(Extents(), 1);
    Mapping b(Extents(), 1, one);
    Holder<Incomplete> *none = nullptr;
    if (a.made != 1 || b.made != 2 || ::pointed(none) != 1)
        return 1;
    return 0;
}
