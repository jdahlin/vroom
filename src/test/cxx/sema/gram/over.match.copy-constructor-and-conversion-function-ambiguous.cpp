// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [over.match.copy]/1, [over.match.best]/2: a converting constructor taking
// const Flip& and Flip's const conversion function to Flop are equally good
// (their first conversions bind the same object, their second ones are
// identities), so the copy-initialization is ambiguous.
struct Flip;
struct Flop {
  Flop();
  Flop(const Flip &); // expected-note {{candidate constructor}}
};
struct Flip {
  operator Flop() const; // expected-note {{candidate function}}
};
Flop flop = Flip(); // expected-error {{conversion from 'Flip' to 'Flop' is ambiguous}}
