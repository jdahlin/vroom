//% flags -frtti
//% skip when=os:windows why=it defines the type information of the Itanium C++ ABI itself, by symbol
/* [impl.clang] the type information of a type no other translation unit has,
   and of a type made of one, is local: an unnamed enumeration, a type of an
   unnamed namespace, one local to a function that is not inline; of one local
   to an inline function it is weak (the bindings are in .symbols).  The C++
   run time is not linked: the program defines what its type information
   names, by symbol. */
#include <stdio.h>
namespace std
{
class type_info
{
  public:
    virtual ~type_info();
    const char *name() const { return named; }
    const char *named;
};
} // namespace std
extern "C" {
const void *_ZTIi[2] = {nullptr, "i"};
const void *_ZTVN10__cxxabiv116__enum_type_infoE[4];
const void *_ZTVN10__cxxabiv117__class_type_infoE[4];
const void *_ZTVN10__cxxabiv119__pointer_type_infoE[4];
const void *_ZTVN10__cxxabiv120__function_type_infoE[4];
const void *_ZTVN10__cxxabiv129__pointer_to_member_type_infoE[4];
}

enum { First } unnamed;
namespace
{
struct OfUnit {};
} // namespace
template <class T> struct Holder {
    T of;
};
auto of_function()
{
    enum Local { Value };
    return Value;
}
inline auto of_inline_function()
{
    enum Local { Value };
    return Value;
}

int main()
{
    Holder<OfUnit> held;
    const std::type_info *types[] = {
        &typeid(&unnamed),
        &typeid(held),
        &typeid(int OfUnit::*),
        &typeid(void (*)(OfUnit)),
        &typeid(decltype(of_function()) *),
        &typeid(decltype(of_inline_function()) *),
    };
    for (const std::type_info *type : types)
        printf("%s\n", type->name());
    return 0;
}
