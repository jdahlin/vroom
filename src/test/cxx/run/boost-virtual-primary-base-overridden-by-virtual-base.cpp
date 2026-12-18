// Boost.Serialization archive_exception: a virtual base (ae) overrides a
// function of the primary virtual base (std::exception) of the class that
// derives from it virtually; its vtable has a virtual thunk with a vcall
// offset, and the constructor builds both bases.
struct E { virtual ~E() {} virtual int w() const { return 1; } };
struct A : virtual E { char b[8]; int w() const override { return 2; } A() { b[0] = 'q'; } };
struct X : virtual A { X() {} };
int main() { X x; E* p = &x; return p->w() == 2 && x.b[0] == 'q' ? 0 : 1; }
