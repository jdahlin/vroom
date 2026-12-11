// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [over.match.conv], [over.ics.rank]/4.4: conversion functions to two
// unrelated classes derived from the reference's class, whose second
// standard conversions neither is better than, are ambiguous.
struct Base {};
struct Derived : Base {};
struct Derived2 : Base {};
struct Both {
  operator Derived &();  // expected-note {{candidate function}}
  operator Derived2 &(); // expected-note {{candidate function}}
};
void f(Both both) { Derived &dr1 = both; }
void g(Both both) {
  Base &br1 = both; // expected-error {{reference initialization of type 'Base &' with initializer of type 'Both' is ambiguous}}
}
