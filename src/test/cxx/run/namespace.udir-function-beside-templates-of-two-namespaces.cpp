// [namespace.udir]/6: the functions of the name in the namespaces that
// using-directives nominate are one overload set, also where each namespace
// declares a function template of the name that cannot be deduced
// (LLVM's llvm::unwrap and llvm::object::unwrap).
struct A;
struct B;
typedef A *AR;
typedef B *BR;

namespace n1 {
inline int unwrap(AR) { return 1; }
template <typename T> inline T unwrap(AR) { return 10; }
} // namespace n1

namespace n2 {
inline int unwrap(BR) { return 2; }
template <typename T> inline T unwrap(BR) { return 20; }
} // namespace n2

using namespace n1;
using namespace n2;

int main()
{
    if (unwrap(static_cast<BR>(nullptr)) != 2)
        return 1;
    if (unwrap(static_cast<AR>(nullptr)) != 1)
        return 2;
    return 0;
}
