/* [class.copy.ctor]/11, /10.1: a union-like class's implicit copy constructor
   is deleted for a variant member with a non-trivial copy constructor; a
   member whose X(const X&) = default stands beside a user-provided X(X&&)
   has a trivial copy constructor, so the union copies (libc++'s
   optional<T> of LLVM's DivRemMapKey with AssertingVH). */
struct Handle {
    int *p;
    Handle() : p(0) {}
    Handle(int *x) : p(x) {}
    Handle(const Handle &) = default;
    Handle(Handle &&R) : p(R.p) { R.p = 0; }
};

struct Match {
    Handle key;
    int *value;
};

template <class T> struct Storage {
    union {
        char none;
        T value;
    };
    bool engaged;
    Storage() : none(), engaged(false) {}
    template <class... A>
    explicit Storage(int, A &&...args) : value{args...}, engaged(true)
    {
    }
};

/* the class's implicit special members are defined where it is complete:
   instantiating it is what the copy's deletion was wrongly diagnosed at */
static_assert(sizeof(Storage<Match>) >= sizeof(Match), "");

int main()
{
    int x = 5;
    Storage<Match> a(0, Handle(&x), &x);
    if (!a.engaged || a.value.value != &x)
        return 1;
    Storage<Match> b = a;
    if (!b.engaged || b.value.value != &x)
        return 3;
    Storage<Match> c;
    if (c.engaged)
        return 2;
    Storage<Match> d = c;
    if (d.engaged)
        return 4;
    return 0;
}
