// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// expected-no-diagnostics
// [over.match.copy]/1.2 (CWG59): a conversion function yielding a prvalue
// of a class derived from the target initializes the object with its base
// subobject.
template <typename T> struct convert_to { operator T() const; };
struct A {};
struct B : A {};
A c1 = convert_to<B>();
A c3 = convert_to<const B>();
