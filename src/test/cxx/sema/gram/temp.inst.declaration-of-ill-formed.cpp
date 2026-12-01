// RUN: %clang_cc1 -std=c++17 -fsyntax-only %s
// [temp.inst]: the declaration whose class specialization failed to
// instantiate is rejected, not left unjudged.
#include "temp.inst.declaration-of-ill-formed.h"
holds_reference<void> first;
