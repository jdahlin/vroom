// [ext:clang_builtin_functions] __builtin_clear_padding takes the address of
// a variable that is the whole object also when its class is not trivially
// copyable, as clang.
/* cxx-run-vflags: -fvir-cxx=only */
struct X {
    char c;
    int i;
    ~X()
    {
    }
};

static X global;

/* the virtual table pointers stay, also of a member object */
struct Polymorphic {
    virtual int seven()
    {
        return 7;
    }
    char c;
};
struct Holder {
    Polymorphic member;
};

__attribute__((noinline)) int dispatch(Polymorphic *p)
{
    return p->seven();
}

static int padding(const X &x)
{
    const unsigned char *p = reinterpret_cast<const unsigned char *>(&x);
    return p[1] | p[2] | p[3];
}

__attribute__((noinline)) int cleared(X parameter)
{
    X local;
    X pair[2];
    __builtin_memset(static_cast<void *>(&local), 0xff, sizeof local);
    __builtin_memset(static_cast<void *>(&global), 0xff, sizeof global);
    __builtin_memset(static_cast<void *>(&parameter), 0xff, sizeof parameter);
    __builtin_memset(static_cast<void *>(pair), 0xff, sizeof pair);
    __builtin_clear_padding(&local);
    __builtin_clear_padding(&(global));
    __builtin_clear_padding((&parameter));
    __builtin_clear_padding(&pair);
    return padding(local) | padding(global) | padding(parameter) |
           padding(pair[0]) | padding(pair[1]);
}

int main()
{
    Holder holder;
    Polymorphic direct;
    __builtin_clear_padding(&holder);
    __builtin_clear_padding(&direct);
    if (dispatch(&holder.member) != 7 || dispatch(&direct) != 7)
        return 2;
    return cleared(X{});
}
