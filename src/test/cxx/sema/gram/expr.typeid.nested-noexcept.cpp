// [expr.unary.noexcept]: typeid of a dereferenced polymorphic pointer may
// throw, also where that typeid stands in another typeid's operand
namespace std
{
class type_info;
}
struct P {
    virtual ~P();
};
template <bool> int f();
template <> int f<true>() = delete;
void g(P *p)
{
    (void)typeid(f<noexcept(typeid(*p))>());
}
