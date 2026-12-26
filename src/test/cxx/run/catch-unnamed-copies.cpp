/* cxx-run-flags: -fexceptions */
/* cxx-run-requires: os!=windows */
/* (trivial_abi for Microsoft's ABI is refused) */
/* [except.handle]/15, [impl.clang]: an exception caught by value is copied and destroyed though the handler gives it no
   name, however objects of its class are passed to functions */
extern "C" int printf(const char *, ...);
int copies;
int destroyed;
template <int> struct __attribute__((trivial_abi)) Trivial {
    int a;
    Trivial(int a) : a(a) {}
    Trivial(const Trivial &from) : a(from.a) { copies++; }
    ~Trivial() { destroyed++; }
};
struct Plain {
    int a;
    Plain(int a) : a(a) {}
    Plain(const Plain &from) : a(from.a) { copies++; }
    ~Plain() { destroyed++; }
};
struct OnlyCopies {
    int a;
    OnlyCopies(int a) : a(a) {}
    OnlyCopies(const OnlyCopies &from) : a(from.a) { copies++; }
};
struct Holds {
    OnlyCopies held;
};
int passed(Trivial<1> value)
{
    return value.a;
}
template <class T> void report(const char *name, T thrown)
{
    copies = destroyed = 0;
    try {
        throw static_cast<T &&>(thrown);
    } catch (T) {
        printf("%s: %d copies, ", name, copies);
    }
    printf("%d destroyed\n", destroyed);
}
void throw_unsettled()
{
    throw Trivial<0>(1);
}
int main()
{
    copies = destroyed = 0;
    try {
        throw_unsettled();
    } catch (Trivial<0>) {
        printf("unsettled: %d copies, ", copies);
    }
    printf("%d destroyed\n", destroyed);
    printf("%d\n", passed(Trivial<1>(5)));
    report("settled", Trivial<1>(1));
    report("plain", Plain(1));
    report("only copies", OnlyCopies(1));
    report("holds", Holds{OnlyCopies(1)});
}
