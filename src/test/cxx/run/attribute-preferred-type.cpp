/* clang's preferred_type on bit-fields (LLVM's Instruction and Value), and
   a later explicit specialization over the class that has them. */
#include <stdio.h>

template <typename T, typename E = void> struct Info {
    static int id() { return 0; }
};
enum class Kind { a, b, c };
struct Bits {
    __attribute__((preferred_type(bool))) unsigned flag : 1;
    __attribute__((preferred_type(Kind))) unsigned kind : 2;
};
template <> struct Info<Bits> {
    static int id() { return 7; }
};
template <typename T, typename E> struct Info;

int main()
{
    Bits b{1, 2};
    printf("%u %u %d %d\n", b.flag, b.kind, Info<Bits>::id(), Info<int>::id());
    return 0;
}
