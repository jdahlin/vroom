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
