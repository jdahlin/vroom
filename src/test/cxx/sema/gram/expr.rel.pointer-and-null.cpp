// RUN: %clang_cc1 -std=c++17 -fsyntax-only %s
// [expr.rel]/2: no null pointer conversion applies to a relational operator's
// operands.
int *p;
bool a = p < 0;
bool b = p >= nullptr;
bool c = nullptr > nullptr;
bool d = p < p;
bool e = p == nullptr;
