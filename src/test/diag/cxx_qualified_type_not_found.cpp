// [basic.lookup.qual]/1: a qualified type name that lookup in the
// nominated namespace does not find is ill-formed (namespace.cpp's typo).
namespace foo {
struct x {};
}
static foo::x test1;
static foo::X test2;
