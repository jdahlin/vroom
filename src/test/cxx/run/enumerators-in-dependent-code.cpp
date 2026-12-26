/* cxx-run-flags: -std=c++20 */
/* [class.access], [dcl.enum]/5: an enumerator of a class's enumeration named through the enumeration alone, and a
   template's local enumerations whose values its arguments decide */
template <class E> constexpr unsigned count_of()
{
    return static_cast<unsigned>(E::Count);
}
template <unsigned N> struct Bits {
    int words[N];
};
class Data
{
    enum Flags { A, B, Count }; /* (private: E::Count names no member of Data) */
    Bits<count_of<Flags>()> bits;

  public:
    int size() const { return sizeof bits; }
};
template <class D> struct Traits {
    enum { Alignment = 16 };
};
template <int A, bool Required> struct Chosen {
    static int run() { return A + Required; }
};
template <int A, class D> int aligned(const D &)
{
    enum { Required = (int(Traits<D>::Alignment) >= A) || !(D::Flags & 1) };
    return Chosen<A, Required>::run();
}
template <class D> int values(const D &)
{
    enum : int { First = sizeof(D), Second, Third = Second * 2 };
    enum class Kind { x = First };
    Kind k = Kind::x;
    switch (k) {
    case Kind::x:
        break;
    }
    int array[Second];
    return First + Second + Third + (int)k + sizeof(array);
}
struct Vector {
    enum { Flags = 1 };
};
int main()
{
    if (Data().size() != 8)
        return 1;
    if (aligned<32>(Vector()) != 32 || aligned<8>(Vector()) != 9)
        return 2;
    return values(1) != 4 + 5 + 10 + 4 + 20 || values('a') != 1 + 2 + 4 + 1 + 8;
}
