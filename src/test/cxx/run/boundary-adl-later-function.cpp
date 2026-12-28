// vbuild-boundary: no-server
// cxx-boundary: missed
// [temp.point]/7, [basic.lookup.argdep]: the header uses call<n::S>, whose
// body calls a function that argument-dependent lookup finds only at the end
// of the translation unit; defined before the main file is read, the call
// finds nothing
#include "boundary-adl-later-function.h"
namespace n
{
int f(S) { return 7; }
} // namespace n
int main() { return use() != 7; }
