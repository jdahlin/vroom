// A new-expression's memory that nothing needs is not allocated, and neither is what
// __builtin_operator_new gives (std::allocator); a call of ::operator new the program writes, and
// memory another function sees, are ([expr.new]/13).  The pointer of a new-expression is not null.
// The deleted object's type is known then, so its virtual destructor is called directly and inlined
// (Shootout-C++/objinst).
// ROW: none
// TARGETS: x64 a64
// LEVEL: -O1
// STAGE: redundant-extensions
// FLAGS: -fvir-cxx=only
// CHECK-NOT: _Z6unusedi: call
// CHECK-NOT: _Z7builtini: call
// COUNT: _Z7writteni: call @_Znwm.*: 1
// COUNT: _Z4seeni: call @_Znwm.*: 1
// CHECK-NOT: _Z4seeni: icmp
// CHECK-NOT: _Z8virtual1b: call
void *operator new(unsigned long);
void operator delete(void *) noexcept;
struct Toggle {
    bool state;
    Toggle(bool s) : state(s)
    {
    }
    virtual ~Toggle()
    {
    }
    virtual bool activate()
    {
        state = !state;
        return state;
    }
};
int unused(int n)
{
    int *p = new int(n);
    int x = *p + 1;
    delete p;
    return x;
}
int builtin(int n)
{
    int *p = static_cast<int *>(__builtin_operator_new(4));
    *p = n;
    int x = *p;
    __builtin_operator_delete(p);
    return x;
}
int written(int n)
{
    ::operator delete(::operator new(4));
    return n;
}
void see(int *);
void seen(int n)
{
    int *p = new int(n);
    if (p)
        see(p);
}
bool virtual1(bool s)
{
    Toggle *t = new Toggle(s);
    bool x = t->activate();
    delete t;
    return x;
}
