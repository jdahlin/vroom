/* cxx-run-flags: -fexceptions */
/* cxx-run-symbols-differ: at -O0 vcc names the personality directly, clang
   through DW.ref, and clang names its exception tables */
// [except.ctor], [expr.new]/20: while the stack unwinds, a block's objects
// live until their destructors run, so the arguments the matching placement
// operator delete is given cannot take their storage
typedef __SIZE_TYPE__ size_t;
struct [[clang::trivial_abi]] Arg {
    long v[8];
    ~Arg() {}
};
int seen;
void *operator new(size_t, Arg) { static char at[64]; return at; }
void operator delete(void *, Arg a) noexcept { seen += a.v[0] == 456; }
struct Watch {
    long v[8];
    ~Watch() { seen += v[0] == 123 ? 10 : 100; }
};
[[gnu::noinline]] void keep(long *p) { asm volatile("" : : "r"(p) : "memory"); }
struct Throws {
    Throws() { throw 1; }
};

int main()
{
    try {
        Watch w{{123}};
        keep(w.v);
        new (Arg{{456}}) Throws;
    } catch (int) {
    }
    return seen != 11;
}
