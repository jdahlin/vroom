/* cxx-run-flags: -std=c++20 -fexceptions */
/* [class.dtor]/15, [class.base.init]/12: moving or destroying an object whose move constructor
   and destructor are only declared here does not instantiate its members' destructors, though its
   default constructor is defaulted; a use of that one does (Perfetto's Regex) */
extern "C" int printf(const char *, ...);
template <class T> struct Owner {
    T *held = nullptr;
    constexpr Owner() = default;
    constexpr Owner(Owner &&other) : held(other.held) { other.held = nullptr; }
    constexpr ~Owner()
    {
        static_assert(sizeof(T) > 0, "deletes an incomplete type");
        delete held;
    }
};
struct Impl;
class Handle {
public:
    Handle(Handle &&) noexcept;
    ~Handle();
    static Handle make();
    int read() const;

private:
    Handle() = default;
    Owner<Impl> impl;
};
class Holder {
public:
    explicit Holder(Handle h) : handle(static_cast<Handle &&>(h)) {}
    Holder(Holder &&) noexcept = default;
    ~Holder() = default;
    Handle handle;
};
/* (Impl is never complete; inline and not called, so nothing here is linked) */
inline int through(Handle h)
{
    Holder one(static_cast<Handle &&>(h));
    Holder two(static_cast<Holder &&>(one));
    return two.handle.read();
}

/* (an aggregate that holds one, each member given: the default constructor is not used) */
struct Data {
    Handle handle;
    bool flag;
};
inline bool given(Handle h)
{
    Data *made = new Data(Data{static_cast<Handle &&>(h), true});
    Data local{Handle::make(), made->flag};
    delete made;
    return local.flag;
}

/* the defaulted default constructor destroys what it made when a later member throws */
struct Loud { Loud() { throw 1; } };
template <int N> struct Counted { Counted() {} ~Counted() { printf("~Counted %d\n", N); } };
struct Partly {
    Partly() = default;
    Partly(int);
    ~Partly();
    Counted<3> first;
    Loud second;
};
int main()
{
    try {
        Partly *p = new Partly;
        printf("made %p\n", static_cast<void *>(p));
    } catch (int) {
        printf("caught\n");
    }
}
