// [expr.const]/13: the address of a member (or base class subobject) of a
// static object that is no constant is a constant; [dcl.constinit]/2: a
// constinit class object initialized by its own constexpr constructor, with
// an _Atomic member (libc++'s memory_resource.cpp).
struct R { int tag; };
struct D : R { int more; };
struct N : R { int more; };
struct Helper {
    struct { D d; N n; } resources;
    char dummy;
};
Helper helper;
struct Holder {
    R* p;
    constexpr Holder(R* x) : p(x) {}
};
template <class T> struct Cell {
    constexpr explicit Cell(T v) : a(v) {}
    _Atomic(T) a;
};
template <class T> struct Box {
    constexpr Box(T v) : cell(v) {}
    Cell<T> cell;
};
struct Plain { int x; int y; };
struct Pair { Plain first; Plain second; };
Pair pair;
constinit R* base_pointer = &helper.resources.n;
constinit int* member_pointer = &pair.second.y;
constinit Holder holder{&helper.resources.d};
constinit Box<R*> box{&helper.resources.d};
int main()
{
    helper.resources.n.tag = 2;
    helper.resources.d.tag = 1;
    if (base_pointer->tag != 2)
        return 1;
    if (member_pointer != &pair.second.y)
        return 2;
    if (holder.p->tag != 1)
        return 3;
    return 0;
}
