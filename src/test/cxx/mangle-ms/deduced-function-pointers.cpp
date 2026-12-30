// [dcl.spec.auto]: the return type of a function template is a pointer to a function, or a member
// function, whose return type is deduced (the names are cl's: clang crashes)
struct Scale { int by(int) { return 0; } };
int twice(int) { return 0; }
template <class T> auto (*pf(T p))(int) { return p; }
template <class C, class T> auto (C::*member())(T) { return &C::by; }
void use()
{
    pf(twice);
    member<Scale, int>();
}
// MANGLE: ??$member@UScale@@H@@YAP8Scale@@EAA?A_PH@ZXZ
// MANGLE: ??$pf@P6AHH@Z@@YAP6A?A_PH@ZP6AHH@Z@Z
