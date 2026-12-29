export module whole;
// (left has read the header before, in its global module fragment, and exports nothing of it)
export extern "C++" {
#include "exported.h"
}
