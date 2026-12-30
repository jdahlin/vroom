/* [dcl.init]/8.2, [class.mi]/4: `Base()` zeroes a base class that has virtual base classes, but not
   its pointers to the tables of where those are, which the most derived object's constructor has
   stored; a pointer to data member becomes null (-1) */
struct Virtual {
    int v;
    Virtual(int n = 7) : v(n) {}
};
struct Plain {
    int number;
};
struct Inner : virtual Virtual {
    int before;
    int Plain::*null;
};
struct Other {
    long long wide;
};
struct Implicit : Other, Inner, virtual Plain {
    int zeroed;
    virtual int get() { return v + before + zeroed + static_cast<int>(wide); }
};
struct Derived : Implicit {
    int own;
    Derived() : Virtual(40), Implicit(), own(2) {}
    int get() override { return Implicit::get() + own; }
};
inline void *operator new(decltype(sizeof 0), void *at) noexcept { return at; }

int main()
{
    alignas(Derived) unsigned char room[sizeof(Derived)];
    for (unsigned char &byte : room)
        byte = 0xaa;
    Implicit *made = ::new (static_cast<void *>(room)) Derived;
    if (made->get() != 42 || made->null)
        return 1;
    Virtual *base = made;
    return base->v != 40;
}
