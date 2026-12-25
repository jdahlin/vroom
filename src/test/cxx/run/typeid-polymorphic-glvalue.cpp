//% flags -frtti
/* [expr.typeid]/3: typeid of a glvalue of polymorphic class type refers to
   the most derived object's type_info: the typeinfo pointer before the
   virtual table's first function ([abi:vtable-components]). */
namespace std {
class type_info {
  public:
    bool operator==(const type_info &o) const
    {
        return this == &o;
    }
};
} // namespace std
extern "C" {
extern const void *const _ZTVN10__cxxabiv117__class_type_infoE[4] = {};
extern const void *const _ZTVN10__cxxabiv120__si_class_type_infoE[4] = {};
/* (of a null *p: none here) */
void __cxa_bad_typeid()
{
    __builtin_trap();
}
}
struct A {
    virtual ~A() {}
};
struct B : A {};
struct C : B {};
int main()
{
    B b;
    C c;
    A *pa = &b;
    A *pc = &c;
    A &ra = c;
    if (!(typeid(*pa) == typeid(B)))
        return 1;
    if (!(typeid(*pc) == typeid(C)))
        return 2;
    if (!(typeid(ra) == typeid(C)))
        return 3;
    if (typeid(*pa) == typeid(A) || typeid(*pc) == typeid(B))
        return 4;
    return 0;
}
