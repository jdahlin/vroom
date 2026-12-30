/* [temp.class.spec.match]: the names in a partial specialization's arguments
   are used by it, not by what names the template */
// std: c++20
template <class, class = void> constexpr bool has_type = false;
template <class T> constexpr bool has_type<T, typename T::type> = true;
struct Parent;
class Child
{
    friend struct Parent;
    typedef void type;
};
struct Open {
    typedef void type;
};
struct Parent {
    static_assert(!has_type<Child>);
    static_assert(has_type<Open>);
};
int main()
{
    return 0;
}
