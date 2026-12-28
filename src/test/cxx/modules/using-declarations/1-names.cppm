module;
#include "names.h"
export module names;
// [module.interface]/5: what an exported using-declaration names is of the global module here
export using N::Letter;
export using N::Number;
export using N::Plain;
export using N::Box;
export using N::Loose;
export using N::loose_one;
export using N::Strict;
export using N::seven;
export using N::three;
export using N::same;
export using N::Small;
export using N::width;
export using N::operator+;
export namespace X { using N::Plain; using N::seven; }

// a using-declaration in a function's body or in a class is not exported, though what holds it is
namespace unseen { int six() { return 6; } struct Six { int six = 6; }; }
template <class T> T later(T x) { using unseen::six; return x + six(); }
export {
int now(int x) { using unseen::six; return later(x) + six(); }
struct Sixes : unseen::Six { using unseen::Six::six; };
inline int at_once = later(1);
}

// ... and one of what its own scope has already, which makes no declaration, exports that
export using ::plain_variable;
export using ::plain_function;
export using ::PlainClass;
export using ::PlainAlias;
export using ::PlainEnumeration;
namespace N { export using N::kept_there; }

// an exported namespace-definition may define members of its classes
export namespace defined {
struct Outside { int one(); static int two; struct Three; template <class T> T four(T); };
int Outside::one() { return 1; }
int Outside::two = 2;
struct Outside::Three { int value = 3; };
template <class T> T Outside::four(T t) { return t + 4; }
}
