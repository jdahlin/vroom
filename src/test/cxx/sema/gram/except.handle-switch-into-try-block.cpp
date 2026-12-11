// RUN: %clang_cc1 -std=c++98 -fcxx-exceptions -fexceptions -fsyntax-only -verify %s
// [except.handle]/2: a switch shall not transfer control into a try block or
// a handler.
void test(int n) {
  switch (n) {
    try { // expected-note {{jump bypasses initialization of try block}}
    case 0: // expected-error {{cannot jump from switch statement to this case label}}
      throw n;
    } catch (...) {
    }
  }
}
void ok(int n) {
  try {
    switch (n) {
    case 0:
      throw n;
    }
  } catch (...) {
  }
}
