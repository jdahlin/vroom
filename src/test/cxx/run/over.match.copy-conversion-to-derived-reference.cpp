// [over.match.copy]/1.2: a conversion function to a reference to a class
// derived from the target (APSIntPtr's operator const APSInt & for an APInt
// parameter, clang's SimpleSValBuilder.cpp): its base subobject is copied.
struct APInt { int v; };
struct APSInt : APInt { bool u; APSInt(int x = 0) : APInt{x}, u(false) {} APSInt(APInt i, bool un) : APInt(i), u(un) {} };
struct Ptr { const APSInt *p; operator const APSInt &() const { return *p; } const APSInt *operator->() const { return p; } };
struct CI { APSInt x; Ptr getValue() const { return Ptr{&x}; } };
int main() { CI c; c.x = APSInt(7); APSInt r(c.getValue(), true); return r.v == 7 && r.u ? 0 : 1; }
