// [dcl.constinit]/1, [class.static.data]/3: constinit on a static data
// member's definition outside its class, which has no initializer (the
// default initialization is constant), is the initializing declaration.
struct id {
    constexpr id() : v(7) {}
    int v;
};
struct D {
    static id i;
    static id j;
};
constinit id D::i;
constinit id D::j = id();

int main()
{
    return D::i.v + D::j.v == 14 ? 0 : 1;
}
