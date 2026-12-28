// cxx-boundary: missed
// [temp.point]/7, [basic.lookup.argdep]: the header uses call<n::S>, whose
// body calls n::f(Base); at the end of the translation unit n::f(S) is the
// better match.  Defined before the main file is read, the call would be the
// other function's, without an error
#include "boundary-adl-better-overload.h"
namespace n
{
int f(S) { return 7; }
} // namespace n
int main() { return use() != 7; }
