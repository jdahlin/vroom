/* cxx-unsupported: dump */
struct E {};
struct P {
    [[no_unique_address]] E e;
    virtual E *f() { return &e; }
};
struct D : E, P {
    D *f() override { return this; }
};
int main()
{
    D d;
}
