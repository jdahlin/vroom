/* [temp.friend]/1, [temp.friend]/5: a friend function template with a
   nested-name-specifier whose signature names a parameter of the class
   template around it: the one of the namespace that each specialization's
   arguments make it (Boost.Serialization's shared_ptr_helper) */
template <class T> struct Shared {
};
template <class T> struct Counted {
};

template <template <class> class Pointer> struct Helper;

namespace archive
{
template <class Archive, class T>
int load(Archive &from, Shared<T> &, const unsigned version);
template <class Archive, class T>
int load(Archive &from, Counted<T> &, const unsigned version);
} // namespace archive

template <template <class> class Pointer> struct Helper {
    template <class Archive, class T>
    friend int archive::load(Archive &from, Pointer<T> &, const unsigned);
    explicit Helper(int given) : value(given)
    {
    }

private:
    int value;
};

namespace archive
{
template <class Archive, class T>
int load(Archive &from, Shared<T> &, const unsigned version)
{
    return from.value + static_cast<int>(version);
}
template <class Archive, class T>
int load(Archive &from, Counted<T> &, const unsigned version)
{
    return from.value - static_cast<int>(version);
}
} // namespace archive

int main()
{
    Helper<Shared> shared(5);
    Helper<Counted> counted(5);
    Shared<int> first;
    Counted<char> second;
    if (archive::load(shared, first, 2) != 7)
        return 1;
    if (archive::load(counted, second, 2) != 3)
        return 2;
    return 0;
}
