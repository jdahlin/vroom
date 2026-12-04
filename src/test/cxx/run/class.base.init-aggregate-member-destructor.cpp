/* [class.base.init]/7 and [dcl.init.aggr]/4.2: a member of an aggregate class
   with a destructor (and no constructor), initialized by a mem-initializer
   from a braced-init-list, is that object: no temporary is made, so the
   destructor runs once, when the enclosing object is destroyed */
extern "C" int printf(const char *, ...);

static int destroyed;
struct E {
    int id;
    ~E()
    {
        destroyed++;
        printf("gone %d\n", id);
    }
};
struct H {
    E a;
    E b;
    int n;
    H() : a{1}, b{2}, n(3) {}
};

int main()
{
    {
        H h;
        if (destroyed != 0 || h.a.id != 1 || h.b.id != 2)
            return 1;
    }
    if (destroyed != 2)
        return 2;
    return 0;
}
