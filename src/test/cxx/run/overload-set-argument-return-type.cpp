// [over.over]/2, [temp.deduct.type]/1: an overload set holding a function
// template, passed to a parameter of function pointer type, selects the
// specialization only if its whole type (return type included, which may
// be a non-deduced context) is the parameter's.  The first get() is then
// not viable and the second is chosen (V8's GetSingleCalendarField with
// Object::ToString).
#include <stdio.h>

template <class T> struct Maybe {
    T v;
};
template <class T> struct MaybeH {
    T *p;
};
template <class T> struct H {
    using MaybeType = MaybeH<T>;
    T *p;
};
struct Obj {};
struct Str {
    int n;
};

static Str text = {7};

struct S {
    template <class T, template <class> class HT>
    static typename HT<Str>::MaybeType ToString(int, HT<T>)
    {
        return {&text};
    }
};

template <class Out> int get(Out &o, Maybe<Out> (*f)(int, H<Obj>))
{
    o = f(0, H<Obj>{}).v;
    return 1;
}
template <class Out> int get(H<Out> &o, MaybeH<Out> (*f)(int, H<Obj>))
{
    o.p = f(0, H<Obj>{}).p;
    return 2;
}

int main()
{
    H<Str> out = {nullptr};
    int which = get(out, S::ToString);
    printf("%d %d\n", which, out.p->n);
    return which == 2 && out.p->n == 7 ? 0 : 1;
}
