// [temp.point]/7: with the header of boundary-adl-better-overload.cpp and no
// better function, call<n::S> is what the header alone makes it
#include "boundary-adl-better-overload.h"
int main() { return use() != 1; }
