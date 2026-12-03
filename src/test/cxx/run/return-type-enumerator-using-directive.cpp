/* [namespace.qual]/2, [abi:expressions] a qualifier found through a using-directive in a function template return type compared with enumerators */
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
int main() { return use() ? 0 : 1; }
