/* [ext:clang_attributes] internal_linkage: a function or variable of
   namespace scope has internal linkage, as with static: its symbol is
   local; on an enumeration or a namespace it is ignored */
int counter __attribute__((internal_linkage)) = 2;
__attribute__((internal_linkage)) int twice(int x) { return 2 * x; }
enum __attribute__((internal_linkage)) E { one = 1 };
namespace N __attribute__((internal_linkage)) {
int three() { return 3; }
}

int main() { return twice(counter) + one - N::three() - 2; }
