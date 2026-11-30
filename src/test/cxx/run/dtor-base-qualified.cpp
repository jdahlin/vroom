/* [class.dtor]/13 and [class.virtual]/16 (example [class.dtor]/1): D_object.B::~B()
   calls B's destructor on the base class subobject, and the qualified name
   suppresses the virtual call */
inline void *operator new(unsigned long, void *p) { return p; }
int count_b, count_d;
struct B {
    virtual ~B() { count_b++; }
};
struct D : B {
    ~D() { count_d++; }
};
typedef B B_alias;

int main()
{
    alignas(D) char storage[sizeof(D)];
    D *d = new (static_cast<void *>(storage)) D;
    d->B::~B();
    if (count_b != 1 || count_d != 0)
        return 1;
    B *p = new (static_cast<void *>(storage)) D;
    p->B_alias::~B();
    if (count_b != 2 || count_d != 0)
        return 2;
    p = new (static_cast<void *>(storage)) D;
    p->~B_alias();
    if (count_b != 3 || count_d != 1)
        return 3;
    return 0;
}
