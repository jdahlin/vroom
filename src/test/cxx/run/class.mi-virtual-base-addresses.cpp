/* [class.mi]/4: where a virtual base class subobject is, the most derived
   object says: known of a variable of the class, read from the object of
   another; a reference and a pointer to it, constant or not */
struct A {
    int x;
    int get()
    {
        return x;
    }
};
struct P {
    int p;
};
struct B : P, virtual A {
    int b;
};
struct Q {
    int q;
};
struct C : Q, B {
    int c;
};
struct Inner : A {
    int i;
};
struct Shared : virtual Inner {
    int s;
};

C object;
static C &read()
{
    return object;
}
/* (by a call: `object` itself makes a constant expression, which clang
   initializes at start-up all the same, [basic.start.static]/2 allows both) */
A &whole = read();
A *address = &read();
B &part = object;
C several[2];

static int of(B &b)
{
    A &a = b;
    a.x++;
    return b.x;
}

int main()
{
    int wrong = 0;
    object.x = 3;
    constexpr A *constant = &object;
    if (constant != address || constant->x != 3)
        return 2;
    wrong += (whole.x != 3 || address->x != 3 || part.x != 3) * 1;
    several[1].x = 9;
    A &second = several[1];
    A *through = &part;
    wrong += (second.x != 9 || through->x != 3) * 2;
    C local;
    local.x = 5;
    A &a = local;
    int (A::*member)() = &A::get;
    wrong += (a.x != 5 || (a.*member)() != 5 || (local.*member)() != 5) * 4;
    B &b = local;
    A *pointer = &b;
    wrong += (pointer != &a || pointer->x != 5) * 8;
    wrong += (of(local) != 6 || a.x != 6) * 16;
    B own;
    own.x = 1;
    wrong += (of(own) != 2) * 32;
    A &&extended = C();
    extended.x = 7;
    wrong += (extended.get() != 7) * 64;
    Shared shared;
    shared.x = 4;
    A &indirect = shared;
    wrong += (indirect.x != 4) * 128;
    C *made = new C;
    A *target = made;
    target->x = 2;
    wrong += (made->x != 2) * 256;
    delete made;
    return wrong != 0;
}
