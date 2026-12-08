// [ext:clang_builtin_functions] a class that is not trivially copyable is no
// argument of __builtin_clear_padding, as clang (bench/vcc-vir-x86.py).
struct Polymorphic {
    virtual void f();
    char c;
};
void clear(Polymorphic *p)
{
    __builtin_clear_padding(p);
}
