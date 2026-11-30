inline void *operator new(__SIZE_TYPE__, void *p) { return p; }
/* [class.dtor]/17 Example 1: B::~B() on an object of a derived class calls
   B's destructor without virtual dispatch, on the B subobject (the second
   base, at a non-zero offset). */
static int log_[8], n;
struct a {
    int pad = 7;
    ~a() { log_[n++] = 1; }
};
struct b {
    virtual ~b() { log_[n++] = 2; }
    int v = 5;
};
struct d : a, b {
    ~d() { log_[n++] = 3; }
};
typedef b b_alias;
int main()
{
    alignas(d) char buffer[sizeof(d)];
    d *p = new (buffer) d;
    p->b::~b();                 /* only b's */
    new (static_cast<b *>(p)) b;
    static_cast<b *>(p)->b_alias::~b_alias();
    if (n != 2 || log_[0] != 2 || log_[1] != 2)
        return 1;
    return 0;
}
