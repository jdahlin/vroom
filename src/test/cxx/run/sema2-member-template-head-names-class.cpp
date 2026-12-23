/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.mem]/1, [temp.dep.type]/1: in a member template's own head outside the class, the class template with its parameters is the class */
enum class Mode { minor, major };
template <Mode m> struct Visitor {
    enum class Object { plain, slots };
    using Count = int;
    template <Object o, Count n, class T> int visit(T t);
    template <class T, Object... os> int several(T t);
    template <Object *o> bool pointer();
    template <Object o> struct Nested;
    template <Object o> static const int constant;
};
template <Mode m>
template <typename Visitor<m>::Object o, typename Visitor<m>::Count n, typename T>
int Visitor<m>::visit(T t)
{
    return o == Object::slots ? t + n : 0;
}
template <Mode m>
template <class T, typename Visitor<m>::Object... os>
int Visitor<m>::several(T t)
{
    return t + sizeof...(os);
}
template <Mode m>
template <typename Visitor<m>::Object *o>
bool Visitor<m>::pointer()
{
    return o == nullptr;
}
template <Mode m>
template <typename Visitor<m>::Object o>
struct Visitor<m>::Nested {
    static const int v = static_cast<int>(o);
};
template <Mode m>
template <typename Visitor<m>::Object o>
const int Visitor<m>::constant = 7 + static_cast<int>(o);
int main()
{
    using V = Visitor<Mode::major>;
    using O = V::Object;
    V v;
    return !(v.visit<O::slots, 4>(3) == 7 && v.several<int, O::plain, O::slots>(1) == 3 &&
             v.pointer<nullptr>() && V::Nested<O::slots>::v == 1 && V::constant<O::slots> == 8);
}
