// [namespace.udir]/1: the lookup of the namespace-name in a using-directive
// considers only namespace names: index, a namespace beside the C
// library function index (clang's lib/Index: using namespace index;).
extern "C" char *index(const char *, int);
namespace clang { namespace index { int f() { return 0; } } }
using namespace clang;
using namespace index;
int main() { return f(); }
