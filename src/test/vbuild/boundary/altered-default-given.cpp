// shared: the default argument another file gives is not the one used
#include "altered-base.h"
template <class T> struct Defaulted;
Defaulted<char> *own() { return nullptr; }
