// missed: a function of the inner namespace hides the outer one
#include "altered-hidden.h"
int own() { return hiding::Outer<int> ? 1 : 2; }
