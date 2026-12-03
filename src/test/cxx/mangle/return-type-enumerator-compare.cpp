/* [abi:expressions] a function template's return type that compares its
   template parameter with enumerators named through a qualifier found by a
   using-directive, [namespace.qual]/2 (llvm's lowerTileDP: Intrinsic::x, in
   llvm, from a class outside it that has `using namespace llvm`) */
namespace std {
template <bool B, class T = void> struct enable_if {};
template <class T> struct enable_if<true, T> {
    typedef T type;
};
template <bool B, class T = void> using enable_if_t = typename enable_if<B, T>::type;
} // namespace std
namespace llvm {
namespace Intrinsic {
typedef unsigned ID;
enum Independent : unsigned { first, second, third };
enum Target : unsigned { fourth = 10, fifth };
} // namespace Intrinsic
} // namespace llvm
using namespace llvm;
struct Lowering {
    template <Intrinsic::ID IntrID>
    std::enable_if_t<IntrID == Intrinsic::first || IntrID == Intrinsic::fifth,
                     bool>
    lower(int);
    bool run(int x) { return lower<Intrinsic::first>(x) || lower<Intrinsic::fifth>(x); }
};
template <Intrinsic::ID IntrID>
std::enable_if_t<IntrID == Intrinsic::first || IntrID == Intrinsic::fifth,
                 bool>
Lowering::lower(int x)
{
    return x != 0;
}
bool use()
{
    Lowering l;
    return l.run(1);
}
// MANGLE: _ZN8Lowering5lowerILj0EEENSt9enable_ifIXooeqT_LN4llvm9Intrinsic11IndependentE0EeqT_LNS3_6TargetE11EEbE4typeEi
// MANGLE: _ZN8Lowering5lowerILj11EEENSt9enable_ifIXooeqT_LN4llvm9Intrinsic11IndependentE0EeqT_LNS3_6TargetE11EEbE4typeEi
