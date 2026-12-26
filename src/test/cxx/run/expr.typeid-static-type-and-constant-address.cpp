//% flags -frtti
/* cxx-run-requires: os!=windows */
/* [expr.typeid]/3-4: typeid of a type-id, or of an expression that is not a
   glvalue of polymorphic class type, is an lvalue of type const
   std::type_info: the type's type_info object ([abi:rtti]), whose address is
   a constant (libc++ std::function's __policy).  The C++ run time that
   defines int's type_info and the vtable of __class_type_info is not linked
   here: this program defines the two objects it names, by their symbols. */
namespace std {
class type_info {
public:
    virtual ~type_info();
    const char *name_;
};
} // namespace std
extern "C" {
const void *_ZTIi[2] = {nullptr, "i"};
const void *_ZTVN10__cxxabiv117__class_type_infoE[4];
}
struct S {
    int x;
};
const std::type_info &f(S s) { return typeid(s); }
const std::type_info &g() { return typeid(int &); }
struct P {
    const std::type_info *t;
};
static constexpr P p = {&typeid(int)};
int main()
{
    S s = {1};
    if (&f(s) != &typeid(S))
        return 1;
    if (static_cast<const void *>(&g()) != static_cast<const void *>(_ZTIi))
        return 2;
    if (p.t != &g())
        return 3;
    return 0;
}
