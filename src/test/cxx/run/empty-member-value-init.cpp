// [intro.object]/8: an empty [[no_unique_address]] member or an empty base
// may share its address with another subobject.  Value-initializing it
// ([dcl.init.general]/8.2: zero-initialization, then the implicit default
// constructor) must not store into that address.  libc++'s unique_ptr's
// deleter (std::default_delete: a defaulted default constructor and a
// converting constructor template, so not an aggregate) lies on its pointer.
extern "C" int printf(const char *, ...);

struct Deleter {
    Deleter() = default;
    template <class U> Deleter(const U &) {}
};

struct Member {
    long pointer;
    [[no_unique_address]] Deleter deleter;
    __attribute__((noinline)) Member(long p) : pointer(p), deleter() {}
};

struct Braced {
    long pointer;
    [[no_unique_address]] Deleter deleter;
    __attribute__((noinline)) Braced(long p) : pointer(p), deleter{} {}
};

struct Value {
    long value;
};

struct Base : Value, Deleter {
    __attribute__((noinline)) Base(long p) : Value{p}, Deleter() {}
};

int main()
{
    Member member(0x1111);
    Braced braced(0x2222);
    Base base(0x3333);
    printf("%lx %lx %lx\n", member.pointer, braced.pointer, base.value);
    return member.pointer != 0x1111 || braced.pointer != 0x2222 ||
           base.value != 0x3333;
}
