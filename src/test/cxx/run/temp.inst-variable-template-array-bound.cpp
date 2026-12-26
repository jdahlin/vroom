/* [dcl.array]/8, [temp.inst]/7: a variable template of an array of unknown bound: each specialization has the
   bound its initializer gives it */
enum class Values { A, B };
template <typename E> constexpr Values values[] = {E::A, E::B};
template <typename T> int sizes[] = {1, 2, sizeof(T)};
template <typename T, T... V> int listed[] = {V...};
template <typename T> const char text[] = "abc";
template <typename T> struct Outer {
    template <typename U> static constexpr U pair[] = {U(1), T(2)};
    template <typename U> static int later[];
};
template <typename T> template <typename U> int Outer<T>::later[] = {sizeof(T), sizeof(U), 7};
static_assert(sizeof(values<Values>) == 2 * sizeof(Values));
static_assert(values<Values>[1] == Values::B);
static_assert(sizeof(listed<int, 4, 5, 6, 7>) == 4 * sizeof(int));
static_assert(sizeof(text<int>) == 4);
static_assert(Outer<int>::pair<int>[1] == 2);

/* [temp.explicit]/3, [dcl.constexpr]/9: constexpr on the explicit instantiation of a variable template */
template <typename T> constexpr T one = T(1);
template constexpr int one<int>;
template const long one<long>;

/* [conv.mem]/2 (CWG170): a pointer to a member of a sibling class compares and converts back */
struct A {};
struct B : A { int i; };
constexpr auto sideways = static_cast<int A::*>(&B::i);
static_assert(static_cast<int B::*>(sideways) == &B::i);

/* [class.compare.default]: a defaulted comparison declared again after its class */
struct Compared {
    int n;
    friend constexpr bool operator==(const Compared &, const Compared &) = default;
};
constexpr bool operator==(const Compared &, const Compared &) noexcept;

int main()
{
    sizes<long>[1] = 5;
    if (sizes<long>[1] != 5 || sizes<char>[1] != 2 || sizes<long>[2] != sizeof(long))
        return 1;
    if (listed<int, 4, 5, 6, 7>[3] != 7 || text<char>[2] != 'c')
        return 2;
    if (Outer<char>::later<long>[0] != 1 || Outer<char>::later<long>[1] != sizeof(long) ||
        sizeof(Outer<char>::later<long>) != 3 * sizeof(int))
        return 3;
    Compared a{3}, b{3};
    if (!(a == b))
        return 4;
    return 0;
}
