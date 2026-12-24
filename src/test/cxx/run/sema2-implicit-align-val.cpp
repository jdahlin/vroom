/* cxx-run-flags: -fsema2 */
/* [impl.clang]: std::align_val_t, which the program declares only later, for an
   object of new-extended alignment */
struct alignas(256) Z { int a = 3; ~Z() {} };
auto *p = new Z; void f() { delete p; delete[] new Z[3]; }
namespace std { enum class align_val_t : __SIZE_TYPE__ {}; }
int main() { Z *z = new Z; int misaligned = reinterpret_cast<__UINTPTR_TYPE__>(z) % 256 != 0; misaligned += z->a != 3; ::operator delete(z, std::align_val_t(256)); return misaligned; }
