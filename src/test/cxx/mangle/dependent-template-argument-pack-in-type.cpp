// [abi:expressions] [abi:mangle.template-arg]: a non-type template parameter of a dependent type whose expression names a member template of a class template with a pack of the template's own (libstdc++'s tuple(_UElements&&...) with _ImplicitCtor); the symbol is clang's
template <bool, class X = void> struct En { using type = X; };
template <class X> struct En<false, X> {};
template <bool Cond> struct TCC {
    template <class... A> static constexpr bool implicit() { return Cond; }
};
template <bool V, class... A>
using ImplicitCtor = typename En<TCC<V>::template implicit<A...>(), bool>::type;
template <class... Ts> struct Tup {
    template <class... U, bool V = true, ImplicitCtor<V, U...> = true>
    constexpr Tup(U &&...) {}
};
int main() { Tup<int> t(1); return 0; }

// MANGLE: _ZN3TupIJiEEC2IJiELb1ETnN2EnIXclsr3TCCIXT0_EEE8implicitIDpT_EEEbE4typeELb1EEEDpOS3_
