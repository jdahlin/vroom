/* a covariant return of the class itself to an empty base at offset 0 needs
   no adjustment */
struct E {};
struct B {
    virtual E *me() { return nullptr; }
};
struct D : B, E {
    D *me() override { return this; }
};
int main()
{
    D one;
    B &b = one;
    return b.me() != static_cast<E *>(&one);
}
