/* cxx-run-vflags: -fvir-cxx=on */
/* [except.pre]/1: function-try-blocks on a function, a constructor with a
   ctor-initializer and a destructor, on the normal path: the body runs, the
   members are constructed and destroyed once ([except.handle]/11: the
   parameters are in scope in the handlers) */
/* cxx-run-flags: -fexceptions */
/* cxx-run-symbols-differ: nothing in the try blocks can throw: vcc emits no
   landing pad or LSDA for them, clang -O0 does (GCC_except_table,
   DW.ref.__gxx_personality_v0, __clang_call_terminate) */
/* nothing throws, and the test links no C++ runtime */
extern "C" {
void __gxx_personality_v0() {}
void *__cxa_begin_catch(void *) noexcept { return nullptr; }
void __cxa_end_catch() {}
void __cxa_rethrow() {}
void _Unwind_Resume() {}
}
namespace std {
void terminate() noexcept {}
}
static int live, made;
struct M {
    int v;
    M(int x) : v(x)
    {
        live++;
        made++;
    }
    ~M() { live--; }
};
struct C {
    M a, b;
    C(int k) try : a(k), b(k + 1) {
        a.v += 10;
    } catch (...) {
        k = -1;
    }
    ~C() try { b.v = 0; } catch (...) {
    }
};
static int twice(int x)
try {
    return 2 * x;
} catch (int e) {
    return x + e;
}
int main()
{
    if (twice(21) != 42)
        return 1;
    {
        C c(1);
        if (c.a.v != 11 || c.b.v != 2 || live != 2)
            return 2;
    }
    if (live != 0 || made != 2)
        return 3;
    return 0;
}
