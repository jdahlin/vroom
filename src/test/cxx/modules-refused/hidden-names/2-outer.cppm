module;
#include "v.h"
export module outer;
import inner;
export int visible();
int module_only();
static int internal();
struct Hidden { int n; };
export Hidden reachable();
export Global with_global();
namespace N { int unexported; export int exported; }
namespace Closed { int one; }
export template <class T> int call(T t) { return t.n; }
