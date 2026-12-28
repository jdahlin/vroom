// shared: what altered-hides.h would hide deduces nothing from a Unboxed
#include "altered-beyond-unboxed.h"
int own() { return around::times_unboxed(around::Unboxed()); }
