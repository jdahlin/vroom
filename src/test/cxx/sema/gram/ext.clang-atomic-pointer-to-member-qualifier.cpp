// RUN: %clang_cc1 -std=c++98 -Wno-c11-extensions -fsyntax-only -verify %s
// [ext:clang_atomic]: _Atomic after a ptr-operator makes the pointer to
// member atomic, as one after * makes the pointer atomic; both spellings
// name the same type.
struct A {};
typedef _Atomic(int(A::*)) atomic_mem_ptr_to_int;
typedef int(A::*_Atomic atomic_mem_ptr_to_int);
typedef int A::*_Atomic atomic_mem_ptr_to_int; // expected-note {{previous definition is here}}
typedef int A::*atomic_mem_ptr_to_int; // expected-error {{typedef redefinition with different types}}
