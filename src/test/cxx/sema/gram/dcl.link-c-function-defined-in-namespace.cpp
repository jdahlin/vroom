// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// expected-no-diagnostics
// [dcl.link]/6, [basic.lookup.unqual]: a function with C language linkage
// first declared at namespace scope and defined in namespace N looks its
// body's names up in N (CWG358).
extern "C" void cwg358_f();
namespace N {
int var;
extern "C" void cwg358_f() { var = 10; }
} // namespace N
