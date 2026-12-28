// the same header after the import: one set of entities
import names;
#include "names.h"
int uses(N::Plain p) { return N::seven() + p.x + N::not_exported() + same(1); }
