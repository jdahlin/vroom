// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [ext:clang_blocks]: without -fblocks a block pointer is an error clang
// recovers from: the variable is declared, and a call through it is one
// through a pointer to its function type.
int (^block)(int, ...); // expected-error {{blocks support disabled - compile with -fblocks or pick a deployment target that supports them}}
void t() { int r = block(10, 1); (void)r; }
