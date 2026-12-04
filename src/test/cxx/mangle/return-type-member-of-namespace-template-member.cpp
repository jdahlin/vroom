/* [abi:expressions] ns::A<args>::B::name in a dependent return type, the
   template-id followed by a member's name: each namespace, the template-id
   and each member's name an <unresolved-qualifier-level>, as clang,

       sr <unresolved-qualifier-level>+ E <base-unresolved-name>

   (LLVM's ConstructDecompositionT.h:
   std::enable_if_t<llvm::remove_cvref_t<U>::UnionTrait::value, void>) */
namespace std {
template <bool B, class T = void> struct enable_if {};
template <class T> struct enable_if<true, T> { typedef T type; };
template <bool B, class T = void> using enable_if_t = typename enable_if<B, T>::type;
template <class T> struct remove_reference { typedef T type; };
template <class T> struct remove_reference<T &> { typedef T type; };
}
namespace llvm {
template <class T> using remove_cvref_t = typename std::remove_reference<T>::type;
template <class T> struct traits { typedef T self; };
}

struct A {
    struct UnionTrait {
        static constexpr bool value = true;
    };
    int v = 7;
};

template <typename U>
std::enable_if_t<llvm::remove_cvref_t<U>::UnionTrait::value, int> get(U &&u)
{
    return u.v;
}

template <typename U>
std::enable_if_t<llvm::traits<U>::self::UnionTrait::value, int> self(U u)
{
    return u.v;
}

int use(A &a)
{
    return get(a) + self(a);
}
// MANGLE: _Z3getIR1AENSt9enable_ifIXsr4llvm14remove_cvref_tIT_E10UnionTraitE5valueEiE4typeEOS3_
// MANGLE: _Z4selfI1AENSt9enable_ifIXsr4llvm6traitsIT_E4self10UnionTraitE5valueEiE4typeES2_
