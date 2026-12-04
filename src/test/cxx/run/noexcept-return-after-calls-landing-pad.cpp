/* a noexcept function whose calls may throw and which returns a value it
   computed before them: its terminate handler falls through to the return,
   so the SSA construction gives the landing pad a parameter for the
   result, which a pad cannot take (SPEC-vir.md 8.8); trivial or dead, it
   goes, at -O1 too (libc++'s function::operator=(function&&), Stockfish) */
/* cxx-run-flags: -fexceptions */
/* cxx-run-symbols-differ: vcc names its LSDA and personality reference with
   local labels (.Lvcclsda, .Lvcc_personality), clang -O0 with symbols
   (GCC_except_table, DW.ref.__gxx_personality_v0, __clang_call_terminate) */
/* nothing throws, and the test links no C++ runtime */
extern "C" {
void __gxx_personality_v0() {}
void _Unwind_Resume() {}
void *__cxa_begin_catch(void *) noexcept { return nullptr; }
}
namespace std {
[[noreturn]] void terminate() noexcept { __builtin_trap(); }
}
struct Base {
    virtual void destroy() = 0;
    virtual void destroy_deallocate() = 0;
    virtual void clone(Base *) = 0;
};
struct Value {
    alignas(16) char buf[24];
    Base *f;
    Value &operator=(decltype(nullptr))
    {
        Base *g = f;
        f = nullptr;
        if ((void *)g == &buf)
            g->destroy();
        else if (g)
            g->destroy_deallocate();
        return *this;
    }
    Value &operator=(Value &&o)
    {
        *this = nullptr;
        if (o.f == nullptr)
            f = nullptr;
        else if ((void *)o.f == &o.buf) {
            f = reinterpret_cast<Base *>(&buf);
            o.f->clone(f);
        } else {
            f = o.f;
            o.f = nullptr;
        }
        return *this;
    }
};
struct Function {
    Value v;
    Function &operator=(Function &&o) noexcept;
};
__attribute__((noinline)) Function &Function::operator=(Function &&o) noexcept
{
    v = static_cast<Value &&>(o.v);
    return *this;
}
int destroyed = 0;
struct Impl : Base {
    void destroy() override { destroyed++; }
    void destroy_deallocate() override { destroyed += 10; }
    void clone(Base *) override {}
};
int main()
{
    Impl i, j;
    Function a, b;
    a.v.f = &i;
    b.v.f = &j;
    Function &r = (a = static_cast<Function &&>(b));
    if (&r != &a || destroyed != 10 || a.v.f != &j || b.v.f != nullptr)
        return 1;
    a = static_cast<Function &&>(b);
    return destroyed == 20 && a.v.f == nullptr ? 0 : 2;
}
