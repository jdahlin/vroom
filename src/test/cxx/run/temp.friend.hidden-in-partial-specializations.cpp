/* [temp.friend]/1: friends that two partial specializations declare with the
   same dependent parameter are functions of their specializations, whatever
   they return.  Boost.OpenMethod's inplace_vptr */
template <class...> struct List {
    static const int size = 0;
};
template <class T> struct List<T> {
    static const int size = 1;
};
template <class C, class... Bases> struct Derives;
template <class C> struct Derives<C> {
    friend auto bases_of(C *) -> List<>;
};
template <class C, class Base> struct Derives<C, Base> {
    friend auto bases_of(C *) -> List<Base>;
};
struct Animal : Derives<Animal> {
};
struct Dog : Animal, Derives<Dog, Animal> {
};

int main()
{
    if (decltype(bases_of(static_cast<Animal *>(nullptr)))::size != 0)
        return 1;
    return decltype(bases_of(static_cast<Dog *>(nullptr)))::size - 1;
}
