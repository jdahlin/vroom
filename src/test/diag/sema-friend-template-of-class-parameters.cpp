/* diag-vxx-flags: -std=c++20 */
/* [temp.friend]/1: a qualified friend function template whose signature names a
   parameter of the class template befriends what the arguments make it, not
   the others of its name */
template <class T> struct Shared {
};
template <class T> struct Counted {
};
template <template <class> class Pointer> struct Helper;
namespace archive
{
template <class A, class T> int load(A &, Shared<T> &);
template <class A, class T> int load(A &, Counted<T> &);
}
template <template <class> class Pointer> struct Helper {
    template <class A, class T> friend int archive::load(A &, Pointer<T> &);

private:
    int value = 4;
};
template <class A, class T> int archive::load(A &from, Shared<T> &)
{
    return from.value;
}
template <class A, class T> int archive::load(A &from, Counted<T> &)
{
    return from.value;
}
int use(Helper<Shared> &from, Shared<int> &friendly, Counted<int> &other)
{
    return archive::load(from, friendly) + archive::load(from, other);
}
