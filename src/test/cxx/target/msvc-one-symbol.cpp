/* Microsoft's ABI: one symbol for what Itanium's has two of, each defined once,
   or the assembler refuses the object (suite-cxx-target.cpp): the implicit
   constructor of a class with a virtual base, for a complete object and for a
   base; and two names for two: a function of a reference to each of two
   template parameter objects; and one for two: what pointers to the first
   virtual function of either base hold */
struct A {
    int a = 1;
};
struct B : virtual A {
    int b;
};
struct C : B {
    int c;
};
B complete;
C with_base;
struct X {
    int i;
};
template <const X &x> int value()
{
    return x.i;
}
template <X x> int through()
{
    return value<x>();
}
int both()
{
    return through<X{1}>() + through<X{2}>();
}
/* read without a pointer of MinGW's (.refptr) */
extern int elsewhere;
int read()
{
    return elsewhere;
}
struct First {
    virtual void first();
};
struct Second {
    virtual void second();
};
struct Overrides : First, Second {
    void first() override;
    void second() override;
};
void (Overrides::*to_first)() = &Overrides::first;
void (Overrides::*to_second)() = &Overrides::second;
