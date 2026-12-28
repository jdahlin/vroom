// missed: declared in the namespace
namespace own {
#include "within-plain.h"
}
int own_namespace() { return own::twice(1); }
