// [dcl.constinit]/2, [expr.const]/2: constant initialization of a class with
// an _Atomic(T) member ([ext:clang_atomic], std::atomic's) by a constexpr
// constructor: an integer, bool, pointer and function pointer.
struct number {
    _Atomic(int) value;
    constexpr explicit number(int n) : value(n) {}
};
struct flag {
    _Atomic(bool) value;
    constexpr explicit flag(bool b) : value(b) {}
};
int target = 7;
struct pointer {
    _Atomic(int *) value;
    constexpr explicit pointer(int *p) : value(p) {}
};
int twice(int n)
{
    return 2 * n;
}
struct function {
    _Atomic(int (*)(int)) value;
    constexpr explicit function(int (*f)(int)) : value(f) {}
};

constinit number n{41};
constinit flag b{true};
constinit pointer p{&target};
constinit function f{twice};
constinit function none{nullptr};

int main()
{
    if (__c11_atomic_load(&n.value, __ATOMIC_RELAXED) != 41)
        return 1;
    if (!__c11_atomic_load(&b.value, __ATOMIC_RELAXED))
        return 2;
    if (*__c11_atomic_load(&p.value, __ATOMIC_RELAXED) != 7)
        return 3;
    if (__c11_atomic_load(&f.value, __ATOMIC_RELAXED)(4) != 8)
        return 4;
    if (__c11_atomic_load(&none.value, __ATOMIC_RELAXED))
        return 5;
    return 0;
}
