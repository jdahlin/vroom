/* [temp.explicit]/11, [abi:vague-vtable]: no virtual table, VTT or type_info
   of a class an explicit instantiation declaration names: the unit with the
   definition has them */
/* cxx-run-units: extern-template-vtables.cpp */
/* cxx-run-flags: -frtti */
#include "units/extern-template-vtables.h"

extern "C" {
extern const void *const _ZTVN10__cxxabiv117__class_type_infoE[4] = {};
extern const void *const _ZTVN10__cxxabiv120__si_class_type_infoE[4] = {};
extern const void *const _ZTVN10__cxxabiv121__vmi_class_type_infoE[4] = {};
} // extern "C"
extern "C" void __cxa_pure_virtual() {}

extern template struct Base<char>;
extern template struct Middle<char>;
extern template struct Out<char>;
extern template struct NoKey<char>;
extern template struct Pure<char>;
extern template struct Plain<char>;

struct D : Out<char> {};
struct P : Pure<char> {
    int p() override { return 6; }
};

int main()
{
    D d;
    P p;
    NoKey<char> n;
    Out<char> o;
    Pure<char> *pure = &p;
    Base<char> *b = &d;
    const std::type_info *types[] = {&typeid(Out<char>), &typeid(NoKey<char>),
                                     &typeid(Plain<char>)};
    int sum = b->f() + d.g() + o.h() + n.p() + pure->p() + pure->q();
    for (const std::type_info *t : types)
        sum += t != nullptr;
    return sum != 24;
}
