// cxx-boundary: missed
// vbuild-boundary: no-server
// [temp.point]/7: as boundary-adl-later-function.cpp, for a second file with
// the same header: the header's own use of call<n::S> is ill-formed before
// any main file is read, so no file shares its analysis
#include "boundary-adl-later-function.h"
namespace n
{
int f(S) { return 9; }
} // namespace n
int main() { return use() != 9; }
