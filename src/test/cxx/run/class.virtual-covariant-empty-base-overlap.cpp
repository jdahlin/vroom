/* [class.virtual]/8, [intro.object]/8: an overrider's covariant result is
   converted to an empty base, which is not at the offset another object of
   its type has */
//% flags -std=c++20
struct E {
};
struct P {
    [[no_unique_address]] E e;
    virtual E *f() { return &e; }
};
struct Between : E {
};
struct D : Between, P {
    D *f() override { return this; }
};
int main()
{
    D d;
    P *p = &d;
    return p->f() != static_cast<E *>(&d) || d.f() != &d;
}
