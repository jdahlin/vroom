/* [dcl.type.decltype]/1.3, [dcl.type.auto.deduct]/5: decltype(auto) of an
   unparenthesized non-type template parameter is the parameter's type;
   its argument a function's address (LLVM's FnConstant<ConstFn>::get) */
struct S {
    int m;
    int g() const { return 7; }
};
constexpr int f() { return 3; }

template <auto F> struct Fn {
    constexpr decltype(auto) get() const { return F; }
};
template <int N> struct Num {
    constexpr decltype(auto) get() const { return N; }
};
template <int S::*P> struct Mem {
    constexpr decltype(auto) get() const { return P; }
};
template <int (S::*P)() const> struct Mfn {
    constexpr decltype(auto) get() const { return P; }
};

static_assert(Fn<f>().get()() == 3, "");
static_assert(Num<2>().get() == 2, "");

int main()
{
    S s = {5};
    if (Fn<f>().get()() != 3 || Num<4>().get() != 4)
        return 1;
    if (s.*(Mem<&S::m>().get()) != 5 || (s.*(Mfn<&S::g>().get()))() != 7)
        return 2;
    return 0;
}
