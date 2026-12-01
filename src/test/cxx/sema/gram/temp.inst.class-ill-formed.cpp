// RUN: %clang_cc1 -std=c++17 -fsyntax-only %s
// [temp.inst]: a class template specialization that the template's arguments
// make ill-formed is rejected at the use that instantiates it.
#include "temp.inst.class-ill-formed.h"
holds_reference<void> first;
has_array<void()> second;
has_array<int> fine;
